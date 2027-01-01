#![allow(dead_code)]

use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::mpsc::{Receiver, RecvTimeoutError};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use worker_net::{
    run_worker, Error, JobResult, JobSpec, OutputStream, Server, ServerConfig, ServerEvent,
    ServerIdentity, WorkerConfig, WorkerRole, WorkerSnapshot,
};

static NEXT_DIR: AtomicU64 = AtomicU64::new(0);

/// Background collector for `ServerEvent`s so tests can wait for and inspect
/// events without losing unrelated ones.
pub struct EventLog {
    events: Arc<Mutex<Vec<ServerEvent>>>,
    stop: Arc<AtomicBool>,
    join: Option<JoinHandle<()>>,
}

impl EventLog {
    pub fn new(rx: Receiver<ServerEvent>) -> Self {
        let events = Arc::new(Mutex::new(Vec::new()));
        let stop = Arc::new(AtomicBool::new(false));
        let thread_events = Arc::clone(&events);
        let thread_stop = Arc::clone(&stop);
        let join = thread::Builder::new()
            .name("test-event-log".to_string())
            .spawn(move || loop {
                match rx.recv_timeout(Duration::from_millis(5)) {
                    Ok(event) => thread_events.lock().unwrap().push(event),
                    Err(RecvTimeoutError::Timeout) => {
                        if thread_stop.load(Ordering::SeqCst) {
                            break;
                        }
                    }
                    Err(RecvTimeoutError::Disconnected) => break,
                }
            })
            .expect("spawn event log collector");
        Self {
            events,
            stop,
            join: Some(join),
        }
    }

    pub fn snapshot(&self) -> Vec<ServerEvent> {
        self.events.lock().unwrap().clone()
    }

    pub fn wait_for<F>(&self, timeout: Duration, predicate: F) -> Option<ServerEvent>
    where
        F: Fn(&ServerEvent) -> bool,
    {
        let deadline = Instant::now() + timeout;
        loop {
            if let Some(event) = self.snapshot().into_iter().find(|event| predicate(event)) {
                return Some(event);
            }
            if Instant::now() >= deadline {
                return None;
            }
            thread::sleep(Duration::from_millis(5));
        }
    }

    pub fn count<F>(&self, predicate: F) -> usize
    where
        F: Fn(&ServerEvent) -> bool,
    {
        self.snapshot()
            .iter()
            .filter(|event| predicate(event))
            .count()
    }
}

impl Drop for EventLog {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::SeqCst);
        if let Some(join) = self.join.take() {
            let _ = join.join();
        }
    }
}

/// Server with fast test timers and a collected event stream.
pub struct TestServer {
    pub server: Server,
    pub events: EventLog,
    pub addr: std::net::SocketAddr,
}

pub fn start_test_server() -> TestServer {
    start_test_server_with(|_| {})
}

pub fn start_test_server_with<F>(configure: F) -> TestServer
where
    F: FnOnce(&mut ServerConfig),
{
    let identity = ServerIdentity::generate().expect("generate server identity");
    let mut config = ServerConfig::new("127.0.0.1:0".parse().unwrap(), identity);
    config.handshake_timeout = Duration::from_millis(900);
    config.registration_timeout = Duration::from_millis(900);
    config.heartbeat_interval = Duration::from_millis(50);
    config.worker_timeout = Duration::from_secs(2);
    config.write_timeout = Duration::from_secs(1);
    configure(&mut config);
    let (server, rx) = Server::start(config).expect("start test server");
    let addr = server.local_addr();
    let events = EventLog::new(rx);
    TestServer {
        server,
        events,
        addr,
    }
}

pub fn test_worker_config(
    addr: std::net::SocketAddr,
    pairing_code: &str,
    name: &str,
    roles: Vec<WorkerRole>,
) -> WorkerConfig {
    let work_dir = unique_work_dir(name);
    let mut config = WorkerConfig::new(addr, pairing_code, name, roles, work_dir)
        .expect("create test worker config");
    config.poll_interval = Duration::from_millis(10);
    config.server_timeout = Duration::from_secs(3);
    config.connect_timeout = Duration::from_millis(400);
    config.handshake_timeout = Duration::from_millis(900);
    config.io_timeout = Duration::from_millis(600);
    config.reconnect_min_backoff = Duration::from_millis(10);
    config.reconnect_max_backoff = Duration::from_millis(40);
    config
}

/// Spawns a worker thread and guarantees it is stopped and joined on drop.
pub struct WorkerGuard {
    pub stop: Arc<AtomicBool>,
    join: Option<JoinHandle<Result<(), Error>>>,
}

impl WorkerGuard {
    pub fn spawn(config: WorkerConfig) -> Self {
        let stop = Arc::new(AtomicBool::new(false));
        let thread_stop = Arc::clone(&stop);
        let join = thread::Builder::new()
            .name("test-worker".to_string())
            .spawn(move || run_worker(config, thread_stop))
            .expect("spawn worker thread");
        Self {
            stop,
            join: Some(join),
        }
    }

    pub fn stop(mut self) -> Result<(), Error> {
        self.stop.store(true, Ordering::SeqCst);
        self.join_thread()
    }

    fn join_thread(&mut self) -> Result<(), Error> {
        match self.join.take() {
            Some(join) => join.join().unwrap_or_else(|_| {
                Err(Error::Protocol("worker test thread panicked".to_string()))
            }),
            None => Ok(()),
        }
    }
}

impl Drop for WorkerGuard {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::SeqCst);
        if let Some(join) = self.join.take() {
            let _ = join.join();
        }
    }
}

pub fn wait_until<F>(timeout: Duration, mut predicate: F) -> bool
where
    F: FnMut() -> bool,
{
    let deadline = Instant::now() + timeout;
    loop {
        if predicate() {
            return true;
        }
        if Instant::now() >= deadline {
            return false;
        }
        thread::sleep(Duration::from_millis(5));
    }
}

pub fn wait_for_worker(test: &TestServer, worker_id: &str, timeout: Duration) -> WorkerSnapshot {
    assert!(
        wait_until(timeout, || test.server.worker(worker_id).is_some()),
        "worker {worker_id} did not register within {timeout:?}; events: {:?}",
        test.events.snapshot()
    );
    let snapshot = test.server.worker(worker_id).expect("worker snapshot");
    let connected = test.events.wait_for(
        timeout,
        |event| matches!(event, ServerEvent::WorkerConnected { worker } if worker.id == worker_id),
    );
    assert!(
        connected.is_some(),
        "missing WorkerConnected event for {worker_id}; events: {:?}",
        test.events.snapshot()
    );
    snapshot
}

pub fn wait_for_job_result(events: &EventLog, job_id: &str, timeout: Duration) -> JobResult {
    match events.wait_for(
        timeout,
        |event| matches!(event, ServerEvent::JobFinished { job_id: id, .. } if id == job_id),
    ) {
        Some(ServerEvent::JobFinished { result, .. }) => result,
        _ => panic!(
            "timed out waiting for JobFinished {job_id}; events: {:?}",
            events.snapshot()
        ),
    }
}

pub fn job_outputs(events: &EventLog, job_id: &str) -> Vec<(OutputStream, String)> {
    events
        .snapshot()
        .into_iter()
        .filter_map(|event| match event {
            ServerEvent::JobOutput {
                job_id: id,
                stream,
                data,
                ..
            } if id == job_id => Some((stream, data)),
            _ => None,
        })
        .collect()
}

pub fn collected_output(events: &EventLog, job_id: &str, stream: OutputStream) -> String {
    job_outputs(events, job_id)
        .into_iter()
        .filter(|(s, _)| *s == stream)
        .map(|(_, data)| data)
        .collect()
}

pub fn unique_work_dir(label: &str) -> PathBuf {
    let id = NEXT_DIR.fetch_add(1, Ordering::SeqCst);
    let safe: String = label
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() { c } else { '_' })
        .collect();
    let dir = std::env::temp_dir()
        .join("fastci-worker-net-integration-tests")
        .join(format!("{safe}-{}-{id}", std::process::id()));
    let _ = fs::remove_dir_all(&dir);
    dir
}

pub fn cleanup_dir(path: &Path) {
    let _ = fs::remove_dir_all(path);
}

/// `cmd /C echo ... & echo ... 1>&2` on Windows, `sh -c echo ...; echo ... 1>&2` elsewhere.
pub fn echo_both_spec(role: WorkerRole, stdout_text: &str, stderr_text: &str) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args([
                "/C".to_string(),
                format!("echo {stdout_text} & echo {stderr_text} 1>&2"),
            ])
            .timeout_ms(10_000)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args([
                "-c".to_string(),
                format!("echo {stdout_text}; echo {stderr_text} 1>&2"),
            ])
            .timeout_ms(10_000)
    }
}

/// Echoes one literal token to stdout using the platform shell.
pub fn echo_literal_spec(role: WorkerRole, text: &str) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args(["/C".to_string(), format!("echo {text}")])
            .timeout_ms(10_000)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args(["-c".to_string(), format!("echo {text}")])
            .timeout_ms(10_000)
    }
}

/// Exits with status 7.
pub fn exit_7_spec(role: WorkerRole) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args(["/C".to_string(), "exit /b 7".to_string()])
            .timeout_ms(10_000)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args(["-c".to_string(), "exit 7".to_string()])
            .timeout_ms(10_000)
    }
}

/// Direct long-running child (no shell, no grandchildren) for timeout tests.
pub fn long_process_spec(role: WorkerRole, timeout_ms: u64) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "ping")
            .args(["-n", "10", "127.0.0.1"])
            .timeout_ms(timeout_ms)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sleep")
            .args(["10"])
            .timeout_ms(timeout_ms)
    }
}

/// Shell job whose direct child spawns a descendant that inherits stdout and
/// stderr, then stays alive until the timeout fires.
pub fn descendant_timeout_spec(role: WorkerRole, timeout_ms: u64) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args([
                "/C".to_string(),
                "start /B ping -n 20 127.0.0.1 & ping -n 20 127.0.0.1".to_string(),
            ])
            .timeout_ms(timeout_ms)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args(["-c".to_string(), "sleep 20 & wait".to_string()])
            .timeout_ms(timeout_ms)
    }
}

/// Shell job that exits successfully while a background descendant keeps the
/// inherited stdout/stderr pipes open.
pub fn descendant_pipe_holder_spec(role: WorkerRole, timeout_ms: u64) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args([
                "/C".to_string(),
                "start /B ping -n 20 127.0.0.1 & echo parent-exit".to_string(),
            ])
            .timeout_ms(timeout_ms)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args(["-c".to_string(), "sleep 20 & echo parent-exit".to_string()])
            .timeout_ms(timeout_ms)
    }
}

/// Direct short-running child (about 0.5-1 second) used to hold a worker busy.
pub fn busy_process_spec(role: WorkerRole) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "ping")
            .args(["-n", "2", "127.0.0.1"])
            .timeout_ms(10_000)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sleep").args(["0.5"]).timeout_ms(10_000)
    }
}

/// Prints the current working directory on the first stdout line.
pub fn scratch_and_env_spec(role: WorkerRole, explicit_value: &str) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args([
                "/C".to_string(),
                "cd & echo explicit=%EXPLICIT_VALUE% secret=%FASTCI_WORKER_NET_TEST_SECRET%"
                    .to_string(),
            ])
            .env("EXPLICIT_VALUE", explicit_value)
            .timeout_ms(10_000)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args([
                "-c".to_string(),
                "pwd; echo \"explicit=${EXPLICIT_VALUE:-missing} secret=${FASTCI_WORKER_NET_TEST_SECRET:-unset}\""
                    .to_string(),
            ])
            .env("EXPLICIT_VALUE", explicit_value)
            .timeout_ms(10_000)
    }
}

pub fn scratch_only_spec(role: WorkerRole) -> JobSpec {
    #[cfg(windows)]
    {
        JobSpec::new(role, "cmd")
            .args(["/C".to_string(), "cd".to_string()])
            .timeout_ms(10_000)
    }
    #[cfg(not(windows))]
    {
        JobSpec::new(role, "sh")
            .args(["-c".to_string(), "pwd".to_string()])
            .timeout_ms(10_000)
    }
}
