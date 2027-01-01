//! Worker client: connects to a controller, executes jobs and reconnects.

use std::collections::BTreeMap;
use std::fmt;
use std::io::{ErrorKind, Read};
use std::net::{SocketAddr, TcpStream};
use std::path::PathBuf;
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::mpsc;
use std::sync::Arc;
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use crate::crypto::{generate_worker_id, is_valid_pin, pairing_psk, random_array, WorkerIdentity};
use crate::error::{Error, Result};
use crate::protocol::{
    self, ClientMessage, SecureChannel, ServerMessage, MAX_FRAME_LEN, MIN_FRAME_LEN,
};
use crate::server::MAX_JOB_OUTPUT_BYTES_LIMIT;
use crate::types::{
    JobAssignment, JobResult, JobSpec, OutputStream, WorkerEvent, WorkerRegistration, WorkerRole,
};

const DEFAULT_CONNECT_TIMEOUT: Duration = Duration::from_secs(5);
const DEFAULT_HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(5);
const DEFAULT_IO_TIMEOUT: Duration = Duration::from_secs(15);
const DEFAULT_POLL_INTERVAL: Duration = Duration::from_millis(50);
const DEFAULT_SERVER_TIMEOUT: Duration = Duration::from_secs(20);
const DEFAULT_RECONNECT_MIN_BACKOFF: Duration = Duration::from_millis(250);
const DEFAULT_RECONNECT_MAX_BACKOFF: Duration = Duration::from_secs(5);
const MAX_CONFIG_DURATION: Duration = Duration::from_secs(24 * 60 * 60);
const JOB_POLL_INTERVAL: Duration = Duration::from_millis(10);
const MAX_JOB_ID_LEN: usize = 128;

/// Configuration for [`run_worker`], [`run_worker_session`] and [`WorkerHandle`].
#[derive(Clone)]
pub struct WorkerConfig {
    /// Controller address (`ip:port`).
    pub server_addr: SocketAddr,
    /// Pairing code shown by the controller. Formatting/case is normalized.
    pub pairing_code: String,
    /// Optional pin: controller fingerprint (32 hex, optional `blake2s:` prefix)
    /// or full controller public key hex (64 hex). A mismatch aborts the
    /// handshake before the worker proves its identity.
    pub pinned_server_key: Option<String>,
    /// Stable worker id. Defaults to a random 128-bit hex id from [`WorkerConfig::new`].
    pub worker_id: String,
    /// Human-friendly worker name.
    pub name: String,
    /// Roles this worker accepts. Must contain at least one role.
    pub roles: Vec<WorkerRole>,
    /// Free-form capabilities advertised to the controller.
    pub capabilities: Vec<String>,
    /// Free-form labels advertised to the controller.
    pub labels: BTreeMap<String, String>,
    /// Base directory for per-job scratch directories. Created on demand.
    pub work_dir: PathBuf,
    /// Per-worker static Noise identity. Defaults to a fresh key from [`WorkerConfig::new`];
    /// set it from [`WorkerIdentity::load_or_create`] to keep a stable key.
    pub identity: WorkerIdentity,
    /// Maximum relayed stdout+stderr bytes per job (excess is discarded and
    /// reported through `output_truncated`).
    pub max_output_bytes: usize,
    /// TCP connect timeout for one attempt.
    pub connect_timeout: Duration,
    /// Total Noise handshake + welcome timeout for one attempt.
    pub handshake_timeout: Duration,
    /// Socket write timeout for encrypted frames.
    pub io_timeout: Duration,
    /// Read poll interval; the worker wakes at least this often to check the
    /// stop flag, job completions and controller liveness.
    pub poll_interval: Duration,
    /// Disconnect when no authenticated controller message arrived for this long.
    pub server_timeout: Duration,
    /// Initial reconnect backoff after a failed/ended session.
    pub reconnect_min_backoff: Duration,
    /// Maximum reconnect backoff (exponential from `reconnect_min_backoff`).
    pub reconnect_max_backoff: Duration,
    /// Maximum accepted frame size (clamped by the protocol's 1 MiB ceiling).
    pub max_frame_len: usize,
}

impl fmt::Debug for WorkerConfig {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("WorkerConfig")
            .field("server_addr", &self.server_addr)
            .field("pairing_code", &"<redacted>")
            .field("pinned_server_key", &self.pinned_server_key)
            .field("worker_id", &self.worker_id)
            .field("name", &self.name)
            .field("roles", &self.roles)
            .field("capabilities", &self.capabilities)
            .field("labels", &self.labels)
            .field("work_dir", &self.work_dir)
            .field("identity", &self.identity)
            .field("max_output_bytes", &self.max_output_bytes)
            .field("connect_timeout", &self.connect_timeout)
            .field("handshake_timeout", &self.handshake_timeout)
            .field("io_timeout", &self.io_timeout)
            .field("poll_interval", &self.poll_interval)
            .field("server_timeout", &self.server_timeout)
            .field("reconnect_min_backoff", &self.reconnect_min_backoff)
            .field("reconnect_max_backoff", &self.reconnect_max_backoff)
            .field("max_frame_len", &self.max_frame_len)
            .finish()
    }
}

impl WorkerConfig {
    /// Creates a configuration with a fresh random worker id and static key.
    ///
    /// Use [`WorkerHandle::spawn`] or [`run_worker`] to run it. To keep the
    /// same identity across restarts, set `identity` from
    /// [`WorkerIdentity::load_or_create`] and persist `worker_id`.
    pub fn new(
        server_addr: SocketAddr,
        pairing_code: impl Into<String>,
        name: impl Into<String>,
        roles: Vec<WorkerRole>,
        work_dir: impl Into<PathBuf>,
    ) -> Result<Self> {
        let config = Self {
            server_addr,
            pairing_code: pairing_code.into(),
            pinned_server_key: None,
            worker_id: generate_worker_id()?,
            name: name.into(),
            roles,
            capabilities: Vec::new(),
            labels: BTreeMap::new(),
            work_dir: work_dir.into(),
            identity: WorkerIdentity::generate()?,
            max_output_bytes: crate::server::DEFAULT_MAX_JOB_OUTPUT_BYTES,
            connect_timeout: DEFAULT_CONNECT_TIMEOUT,
            handshake_timeout: DEFAULT_HANDSHAKE_TIMEOUT,
            io_timeout: DEFAULT_IO_TIMEOUT,
            poll_interval: DEFAULT_POLL_INTERVAL,
            server_timeout: DEFAULT_SERVER_TIMEOUT,
            reconnect_min_backoff: DEFAULT_RECONNECT_MIN_BACKOFF,
            reconnect_max_backoff: DEFAULT_RECONNECT_MAX_BACKOFF,
            max_frame_len: MAX_FRAME_LEN,
        };
        config.validate()?;
        Ok(config)
    }

    /// Replaces the generated static identity with a supplied one.
    pub fn with_identity(mut self, identity: WorkerIdentity) -> Self {
        self.identity = identity;
        self
    }

    /// Pins the controller fingerprint or public key hex.
    pub fn with_pinned_server_key(mut self, pin: impl Into<String>) -> Self {
        self.pinned_server_key = Some(pin.into());
        self
    }

    fn validate(&self) -> Result<()> {
        if self.server_addr.port() == 0 {
            return Err(Error::InvalidConfig(
                "server_addr must not use port 0".to_string(),
            ));
        }
        pairing_psk(&self.pairing_code)?;
        if let Some(pin) = &self.pinned_server_key {
            if !is_valid_pin(pin) {
                return Err(Error::InvalidConfig(
                    "pinned_server_key must be a 32-hex-character fingerprint or 64-hex-character public key"
                        .to_string(),
                ));
            }
        }
        WorkerRegistration {
            worker_id: self.worker_id.clone(),
            name: self.name.clone(),
            roles: self.roles.clone(),
            capabilities: self.capabilities.clone(),
            labels: self.labels.clone(),
        }
        .validate_reason()
        .map_err(Error::InvalidConfig)?;
        if self.work_dir.as_os_str().is_empty() {
            return Err(Error::InvalidConfig(
                "work_dir must not be empty".to_string(),
            ));
        }
        if self.max_output_bytes == 0 || self.max_output_bytes > MAX_JOB_OUTPUT_BYTES_LIMIT {
            return Err(Error::InvalidConfig(format!(
                "max_output_bytes must be between 1 and {MAX_JOB_OUTPUT_BYTES_LIMIT}"
            )));
        }
        validate_duration("connect_timeout", self.connect_timeout)?;
        validate_duration("handshake_timeout", self.handshake_timeout)?;
        validate_duration("io_timeout", self.io_timeout)?;
        validate_duration("poll_interval", self.poll_interval)?;
        if self.poll_interval < Duration::from_millis(1) {
            return Err(Error::InvalidConfig(
                "poll_interval must be at least 1 ms".to_string(),
            ));
        }
        validate_duration("server_timeout", self.server_timeout)?;
        if self.server_timeout <= self.poll_interval {
            return Err(Error::InvalidConfig(
                "server_timeout must be greater than poll_interval".to_string(),
            ));
        }
        validate_duration("reconnect_min_backoff", self.reconnect_min_backoff)?;
        validate_duration("reconnect_max_backoff", self.reconnect_max_backoff)?;
        if self.reconnect_max_backoff < self.reconnect_min_backoff {
            return Err(Error::InvalidConfig(
                "reconnect_max_backoff must be greater than or equal to reconnect_min_backoff"
                    .to_string(),
            ));
        }
        if !(MIN_FRAME_LEN..=MAX_FRAME_LEN).contains(&self.max_frame_len) {
            return Err(Error::InvalidConfig(format!(
                "max_frame_len must be between {MIN_FRAME_LEN} and {MAX_FRAME_LEN} bytes"
            )));
        }
        Ok(())
    }
}

fn validate_duration(name: &str, value: Duration) -> Result<()> {
    if value.is_zero() {
        return Err(Error::InvalidConfig(format!(
            "{name} must be greater than zero"
        )));
    }
    if value > MAX_CONFIG_DURATION {
        return Err(Error::InvalidConfig(format!(
            "{name} must not exceed {} seconds",
            MAX_CONFIG_DURATION.as_secs()
        )));
    }
    Ok(())
}

/// A handle to a background worker thread (for example owned by a GPUI app).
///
/// Dropping the handle requests stop and joins the thread. Call
/// [`WorkerHandle::request_stop`] for a non-blocking stop, or
/// [`WorkerHandle::stop`] to stop and join deterministically.
pub struct WorkerHandle {
    stop: Arc<AtomicBool>,
    join: Option<JoinHandle<Result<()>>>,
}

impl fmt::Debug for WorkerHandle {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("WorkerHandle")
            .field("stop_requested", &self.stop.load(Ordering::SeqCst))
            .field("finished", &self.is_finished())
            .finish()
    }
}

impl WorkerHandle {
    /// Spawns a worker with its own stop flag.
    pub fn spawn(config: WorkerConfig) -> Result<Self> {
        Self::spawn_with_stop(config, Arc::new(AtomicBool::new(false)))
    }

    /// Spawns a worker using a caller-provided stop flag.
    pub fn spawn_with_stop(config: WorkerConfig, stop: Arc<AtomicBool>) -> Result<Self> {
        config.validate()?;
        let thread_stop = Arc::clone(&stop);
        let join = thread::Builder::new()
            .name("worker-net-client".to_string())
            .spawn(move || run_worker(config, thread_stop))?;
        Ok(Self {
            stop,
            join: Some(join),
        })
    }

    /// The shared stop flag controlling this worker.
    pub fn stop_flag(&self) -> Arc<AtomicBool> {
        Arc::clone(&self.stop)
    }

    /// Asks the worker to stop without blocking.
    pub fn request_stop(&self) {
        self.stop.store(true, Ordering::SeqCst);
    }

    /// `true` once the background thread has finished.
    pub fn is_finished(&self) -> bool {
        self.join
            .as_ref()
            .map(|handle| handle.is_finished())
            .unwrap_or(true)
    }

    /// Requests stop and joins the worker thread.
    pub fn stop(&mut self) -> Result<()> {
        self.stop.store(true, Ordering::SeqCst);
        self.join_thread()
    }

    /// Waits for the worker thread to finish without changing the stop flag.
    ///
    /// The worker only exits after stop is requested (or its configuration is
    /// rejected immediately), so normally use [`WorkerHandle::stop`].
    pub fn join(mut self) -> Result<()> {
        self.join_thread()
    }

    fn join_thread(&mut self) -> Result<()> {
        match self.join.take() {
            Some(handle) => handle
                .join()
                .unwrap_or_else(|_| Err(Error::Protocol("worker thread panicked".to_string()))),
            None => Ok(()),
        }
    }
}

impl Drop for WorkerHandle {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::SeqCst);
        if let Some(handle) = self.join.take() {
            let _ = handle.join();
        }
    }
}

/// Runs a worker until `stop` becomes `true`.
///
/// The worker connects, registers, serves jobs and reconnects with exponential
/// backoff after handshake, pairing, network or controller failures. Returns
/// `Ok(())` after a stop request; configuration errors are returned immediately.
/// For event logging use [`run_worker_observed`].
pub fn run_worker(config: WorkerConfig, stop: Arc<AtomicBool>) -> Result<()> {
    run_worker_observed(config, stop, |_| {})
}

/// Like [`run_worker`], but invokes `observer` with lifecycle events (useful
/// for CLI output). The callback runs on the worker thread.
pub fn run_worker_observed<F>(
    config: WorkerConfig,
    stop: Arc<AtomicBool>,
    mut observer: F,
) -> Result<()>
where
    F: FnMut(WorkerEvent),
{
    config.validate()?;
    let mut backoff = config.reconnect_min_backoff;
    while !stop.load(Ordering::SeqCst) {
        observer(WorkerEvent::Connecting {
            server_addr: config.server_addr,
        });
        let started = Instant::now();
        match run_session(&config, &stop, &mut observer) {
            SessionOutcome::Stopped => return Ok(()),
            SessionOutcome::Failed { error, registered } => {
                if stop.load(Ordering::SeqCst) {
                    return Ok(());
                }
                if registered {
                    observer(WorkerEvent::Disconnected {
                        reason: error.to_string(),
                    });
                } else {
                    observer(WorkerEvent::AttemptFailed {
                        error: error.to_string(),
                    });
                }
                if started.elapsed() >= config.reconnect_max_backoff.max(Duration::from_secs(5)) {
                    backoff = config.reconnect_min_backoff;
                }
                observer(WorkerEvent::ReconnectScheduled {
                    delay_ms: backoff.as_millis().min(u64::MAX as u128) as u64,
                });
                if !sleep_unless_stopped(&stop, backoff) {
                    return Ok(());
                }
                backoff = backoff.saturating_mul(2).min(config.reconnect_max_backoff);
            }
        }
    }
    Ok(())
}

/// Performs exactly one connection attempt and serves jobs until `stop` is set
/// or the session fails. Does not retry.
///
/// This is useful for diagnostics and tests: wrong pairing codes return
/// [`Error::PairingRejected`], pin mismatches return
/// [`Error::FingerprintMismatch`] and registration refusals return
/// [`Error::RegistrationRejected`]. Returns `Ok(())` when stopped cleanly.
pub fn run_worker_session(config: &WorkerConfig, stop: Arc<AtomicBool>) -> Result<()> {
    config.validate()?;
    let mut observer = |_event: WorkerEvent| {};
    match run_session(config, &stop, &mut observer) {
        SessionOutcome::Stopped => Ok(()),
        SessionOutcome::Failed { error, .. } => Err(error),
    }
}

enum SessionOutcome {
    Stopped,
    Failed { error: Error, registered: bool },
}

fn sleep_unless_stopped(stop: &AtomicBool, total: Duration) -> bool {
    let deadline = Instant::now() + total;
    while !stop.load(Ordering::SeqCst) {
        let now = Instant::now();
        if now >= deadline {
            return true;
        }
        // Keep stop latency small even when the backoff is seconds long.
        thread::sleep((deadline - now).min(Duration::from_millis(20)));
    }
    false
}

struct ActiveJob {
    job_id: String,
    cancel: Arc<AtomicBool>,
    handle: Option<JoinHandle<()>>,
}

fn run_session<F>(config: &WorkerConfig, stop: &AtomicBool, observer: &mut F) -> SessionOutcome
where
    F: FnMut(WorkerEvent),
{
    if stop.load(Ordering::SeqCst) {
        return SessionOutcome::Stopped;
    }
    let psk = match pairing_psk(&config.pairing_code) {
        Ok(psk) => psk,
        Err(error) => {
            return SessionOutcome::Failed {
                error,
                registered: false,
            }
        }
    };

    let mut stream = match TcpStream::connect_timeout(&config.server_addr, config.connect_timeout) {
        Ok(stream) => stream,
        Err(error) => {
            return SessionOutcome::Failed {
                error: Error::Io(error),
                registered: false,
            }
        }
    };
    if stop.load(Ordering::SeqCst) {
        return SessionOutcome::Stopped;
    }
    let _ = stream.set_nodelay(true);

    let handshake = match protocol::client_handshake(
        &mut stream,
        &config.identity,
        &psk,
        config.pinned_server_key.as_deref(),
        config.handshake_timeout,
    ) {
        Ok(handshake) => handshake,
        Err(error) => {
            return SessionOutcome::Failed {
                error,
                registered: false,
            }
        }
    };
    if stop.load(Ordering::SeqCst) {
        return SessionOutcome::Stopped;
    }
    let fingerprint = handshake.server_fingerprint.clone();
    let channel = match SecureChannel::new(&stream, handshake.transport, config.max_frame_len) {
        Ok(channel) => channel,
        Err(error) => {
            return SessionOutcome::Failed {
                error,
                registered: false,
            }
        }
    };
    drop(stream);
    if let Err(error) = channel.set_write_timeout(Some(config.io_timeout)) {
        return SessionOutcome::Failed {
            error,
            registered: false,
        };
    }
    if let Err(error) = channel.set_read_timeout(Some(config.poll_interval)) {
        return SessionOutcome::Failed {
            error,
            registered: false,
        };
    }

    let registration = WorkerRegistration {
        worker_id: config.worker_id.clone(),
        name: config.name.clone(),
        roles: config.roles.clone(),
        capabilities: config.capabilities.clone(),
        labels: config.labels.clone(),
    };
    if let Err(error) = channel.send(&ClientMessage::Register(registration)) {
        return SessionOutcome::Failed {
            error,
            registered: false,
        };
    }

    // Wait for Welcome (or an explicit registration refusal) within the
    // handshake deadline. Read timeouts just wake us to poll the stop flag.
    let welcome_deadline = Instant::now()
        .checked_add(config.handshake_timeout)
        .unwrap_or_else(|| Instant::now() + MAX_CONFIG_DURATION);
    let mut server_heartbeat: Option<Duration> = None;
    loop {
        if stop.load(Ordering::SeqCst) {
            return SessionOutcome::Stopped;
        }
        match channel.recv::<ServerMessage>() {
            Ok(ServerMessage::Welcome {
                worker_id,
                heartbeat_interval_ms,
            }) => {
                if worker_id != config.worker_id {
                    return SessionOutcome::Failed {
                        error: Error::Protocol(format!(
                            "controller welcomed unexpected worker id `{worker_id}`"
                        )),
                        registered: false,
                    };
                }
                if heartbeat_interval_ms > 0 {
                    server_heartbeat = Some(
                        Duration::from_millis(heartbeat_interval_ms).min(MAX_CONFIG_DURATION),
                    );
                }
                break;
            }
            Ok(ServerMessage::Error { code, message }) => {
                return SessionOutcome::Failed {
                    error: Error::RegistrationRejected { code, message },
                    registered: false,
                };
            }
            Ok(other) => {
                return SessionOutcome::Failed {
                    error: Error::Protocol(format!(
                        "unexpected controller message before welcome: {other:?}"
                    )),
                    registered: false,
                };
            }
            Err(error) if error.is_timeout() => {
                if Instant::now() >= welcome_deadline {
                    return SessionOutcome::Failed {
                        error: Error::Protocol(
                            "timed out waiting for registration welcome".to_string(),
                        ),
                        registered: false,
                    };
                }
            }
            Err(error) => {
                return SessionOutcome::Failed {
                    error,
                    registered: false,
                };
            }
        }
    }

    observer(WorkerEvent::Connected {
        worker_id: config.worker_id.clone(),
        worker_name: config.name.clone(),
        server_fingerprint: fingerprint,
    });

    let (done_tx, done_rx) = mpsc::channel::<JobResult>();
    let mut active_job: Option<ActiveJob> = None;
    let mut last_server_seen = Instant::now();
    // Respect the heartbeat interval advertised by the controller: if it
    // sends pings further apart than our configured timeout, wait at least
    // two intervals instead of dropping an otherwise healthy connection.
    let effective_server_timeout = match server_heartbeat {
        Some(interval) => config.server_timeout.max(interval.saturating_mul(2)),
        None => config.server_timeout,
    };

    let outcome = 'session: loop {
        // Forward any finished job to the controller. Job threads only send
        // Done after their stdout/stderr reader threads have been joined, so
        // all JobOutput frames precede JobFinished.
        while let Ok(result) = done_rx.try_recv() {
            if let Some(active) = active_job.take() {
                if active.job_id == result.job_id {
                    if let Some(handle) = active.handle {
                        let _ = handle.join();
                    }
                    if let Err(error) = channel.send(&ClientMessage::JobFinished(result)) {
                        break 'session SessionOutcome::Failed {
                            error,
                            registered: true,
                        };
                    }
                } else {
                    // Defensive: keep the real active job if a stale result arrives.
                    active_job = Some(active);
                }
            }
        }

        if stop.load(Ordering::SeqCst) {
            break 'session SessionOutcome::Stopped;
        }
        if last_server_seen.elapsed() > effective_server_timeout {
            break 'session SessionOutcome::Failed {
                error: Error::Timeout,
                registered: true,
            };
        }

        match channel.recv::<ServerMessage>() {
            Ok(message) => {
                last_server_seen = Instant::now();
                match message {
                    ServerMessage::Ping { nonce } => {
                        if let Err(error) = channel.send(&ClientMessage::Pong { nonce }) {
                            break 'session SessionOutcome::Failed {
                                error,
                                registered: true,
                            };
                        }
                    }
                    ServerMessage::Job(assignment) => {
                        let busy = active_job.is_some();
                        match validate_assignment_for_worker(&config.roles, busy, &assignment) {
                            Err(reason) => {
                                if let Err(error) = channel.send(&ClientMessage::JobRejected {
                                    job_id: assignment.job_id,
                                    reason,
                                }) {
                                    break 'session SessionOutcome::Failed {
                                        error,
                                        registered: true,
                                    };
                                }
                            }
                            Ok(spec) => {
                                let job_id = assignment.job_id;
                                if let Err(error) = channel.send(&ClientMessage::JobAccepted {
                                    job_id: job_id.clone(),
                                }) {
                                    break 'session SessionOutcome::Failed {
                                        error,
                                        registered: true,
                                    };
                                }
                                let cancel = Arc::new(AtomicBool::new(false));
                                let job_channel = Arc::clone(&channel);
                                let job_done_tx = done_tx.clone();
                                let job_worker_id = config.worker_id.clone();
                                let job_work_dir = config.work_dir.clone();
                                let job_max_output = config.max_output_bytes;
                                let job_cancel = Arc::clone(&cancel);
                                let thread_job_id = job_id.clone();
                                let worker_dir = job_work_dir;
                                let spawned = thread::Builder::new()
                                    .name(format!(
                                        "worker-job-{}",
                                        sanitize_name(&thread_job_id, 32)
                                    ))
                                    .spawn(move || {
                                        let result = execute_job(
                                            thread_job_id,
                                            spec,
                                            job_worker_id,
                                            worker_dir,
                                            job_max_output,
                                            job_cancel,
                                            job_channel,
                                        );
                                        let _ = job_done_tx.send(result);
                                    });
                                match spawned {
                                    Ok(handle) => {
                                        active_job = Some(ActiveJob {
                                            job_id,
                                            cancel,
                                            handle: Some(handle),
                                        });
                                    }
                                    Err(error) => {
                                        let result = JobResult {
                                            job_id,
                                            exit_code: None,
                                            duration_ms: 0,
                                            timed_out: false,
                                            output_truncated: false,
                                            error: Some(format!(
                                                "failed to start job thread: {error}"
                                            )),
                                        };
                                        if let Err(error) =
                                            channel.send(&ClientMessage::JobFinished(result))
                                        {
                                            break 'session SessionOutcome::Failed {
                                                error,
                                                registered: true,
                                            };
                                        }
                                    }
                                }
                            }
                        }
                    }
                    ServerMessage::Error { code, message } => {
                        break 'session SessionOutcome::Failed {
                            error: Error::Protocol(format!(
                                "controller reported error ({code}): {message}"
                            )),
                            registered: true,
                        };
                    }
                    ServerMessage::Welcome { .. } => {
                        break 'session SessionOutcome::Failed {
                            error: Error::Protocol(
                                "controller sent a duplicate welcome".to_string(),
                            ),
                            registered: true,
                        };
                    }
                }
            }
            Err(error) if error.is_timeout() => {
                // Polling wake-up: loop back to check done_rx, stop and liveness.
                continue;
            }
            Err(error) => {
                break 'session SessionOutcome::Failed {
                    error,
                    registered: true,
                };
            }
        }
    };

    // Clean up any running job before tearing down the channel. Cancellation
    // terminates the job's process tree; the job thread then joins readers and
    // exits.
    if let Some(mut active) = active_job.take() {
        active.cancel.store(true, Ordering::SeqCst);
        if let Some(handle) = active.handle.take() {
            let _ = handle.join();
        }
    }
    channel.shutdown();
    outcome
}

/// Worker-side acceptance check for an incoming job.
///
/// Role mismatch, a busy worker, malformed ids and invalid job specs are
/// rejected without spawning anything. This is enforced independently of the
/// controller's dispatch checks.
fn validate_assignment_for_worker(
    roles: &[WorkerRole],
    busy: bool,
    assignment: &JobAssignment,
) -> std::result::Result<JobSpec, String> {
    if !roles.contains(&assignment.role) {
        return Err(format!(
            "worker does not provide the `{}` role",
            assignment.role
        ));
    }
    if busy {
        return Err("worker is already executing another job".to_string());
    }
    if assignment.job_id.is_empty()
        || assignment.job_id.len() > MAX_JOB_ID_LEN
        || !assignment
            .job_id
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.' | b':'))
    {
        return Err("invalid job id".to_string());
    }
    let spec = assignment.to_spec();
    spec.validate_reason()?;
    Ok(spec)
}

fn sanitize_name(value: &str, max_len: usize) -> String {
    value
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '-' || c == '_' {
                c
            } else {
                '_'
            }
        })
        .take(max_len)
        .collect()
}

fn create_scratch_dir(
    work_dir: &std::path::Path,
    job_id: &str,
) -> std::result::Result<PathBuf, String> {
    std::fs::create_dir_all(work_dir)
        .map_err(|err| format!("failed to create work_dir `{}`: {err}", work_dir.display()))?;
    let random = random_array::<6>()
        .map(hex::encode)
        .map_err(|err| format!("failed to generate scratch directory name: {err}"))?;
    let dir = work_dir.join(format!("job-{}-{random}", sanitize_name(job_id, 48)));
    std::fs::create_dir(&dir).map_err(|err| {
        format!(
            "failed to create scratch directory `{}`: {err}",
            dir.display()
        )
    })?;
    Ok(dir)
}

/// Environment variables inherited from the worker process by every job.
/// Everything else (API tokens, cloud credentials, SSH agents, ...) is cleared.
#[cfg(windows)]
const INHERITED_ENV_VARS: &[&str] = &[
    "PATH",
    "PATHEXT",
    "SystemRoot",
    "WINDIR",
    "COMSPEC",
    "TEMP",
    "TMP",
    "USERPROFILE",
    "HOME",
    "OS",
    "NUMBER_OF_PROCESSORS",
    "PROCESSOR_ARCHITECTURE",
];

#[cfg(not(windows))]
const INHERITED_ENV_VARS: &[&str] = &[
    "PATH", "HOME", "TMPDIR", "TMP", "TEMP", "USER", "LOGNAME", "LANG", "LC_ALL", "LC_CTYPE", "TZ",
];

struct OutputBudget {
    limit: usize,
    used: AtomicUsize,
    truncated: AtomicBool,
}

impl OutputBudget {
    fn new(limit: usize) -> Self {
        Self {
            limit,
            used: AtomicUsize::new(0),
            truncated: AtomicBool::new(false),
        }
    }

    /// Reserves up to `requested` bytes from the job's output budget.
    /// Returns how many bytes may be forwarded (possibly 0).
    fn take(&self, requested: usize) -> usize {
        let mut current = self.used.load(Ordering::Relaxed);
        loop {
            let remaining = self.limit.saturating_sub(current);
            if remaining == 0 {
                if requested > 0 {
                    self.truncated.store(true, Ordering::Relaxed);
                }
                return 0;
            }
            let granted = remaining.min(requested);
            if granted < requested {
                self.truncated.store(true, Ordering::Relaxed);
            }
            match self.used.compare_exchange_weak(
                current,
                current + granted,
                Ordering::Relaxed,
                Ordering::Relaxed,
            ) {
                Ok(_) => return granted,
                Err(actual) => current = actual,
            }
        }
    }

    fn is_truncated(&self) -> bool {
        self.truncated.load(Ordering::Relaxed)
    }
}

fn elapsed_ms(started: Instant) -> u64 {
    started.elapsed().as_millis().min(u64::MAX as u128) as u64
}

#[allow(clippy::too_many_arguments)]
fn spawn_output_reader<R: Read + Send + 'static>(
    reader: R,
    stream: OutputStream,
    channel: Arc<SecureChannel>,
    job_id: String,
    budget: Arc<OutputBudget>,
    chunk_size: usize,
) -> std::io::Result<JoinHandle<()>> {
    thread::Builder::new()
        .name(format!("worker-output-{stream}"))
        .spawn(move || output_reader_loop(reader, stream, channel, job_id, budget, chunk_size))
}

fn output_reader_loop<R: Read>(
    mut reader: R,
    stream: OutputStream,
    channel: Arc<SecureChannel>,
    job_id: String,
    budget: Arc<OutputBudget>,
    chunk_size: usize,
) {
    let mut buffer = vec![0u8; chunk_size.max(1)];
    loop {
        match reader.read(&mut buffer) {
            Ok(0) => break,
            Ok(n) => {
                let take = budget.take(n);
                if take > 0 {
                    let data = String::from_utf8_lossy(&buffer[..take]).into_owned();
                    let message = ClientMessage::JobOutput {
                        job_id: job_id.clone(),
                        stream,
                        data,
                    };
                    if channel.send(&message).is_err() {
                        // The session loop owns reconnect/cleanup. Keep draining
                        // nothing further; dropping the pipe handle is enough.
                        break;
                    }
                }
            }
            Err(err) if err.kind() == ErrorKind::Interrupted => continue,
            Err(_) => break,
        }
    }
}

/// Sends SIGKILL to the process group led by `pid` (created with
/// `CommandExt::process_group(0)` on Unix).
#[cfg(unix)]
fn kill_unix_process_group(pid: u32) {
    let Ok(raw) = i32::try_from(pid) else {
        return;
    };
    if let Some(pgid) = rustix::process::Pid::from_raw(raw) {
        let _ = rustix::process::kill_process_group(pgid, rustix::process::Signal::KILL);
    }
}

/// Fallback process-tree kill for Windows when Job Object containment is
/// unavailable: `taskkill /T` walks the child tree while the direct child is
/// still alive.
#[cfg(windows)]
fn kill_windows_tree(pid: u32) {
    use std::os::windows::process::CommandExt;
    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    let _ = Command::new("taskkill")
        .args(["/PID", &pid.to_string(), "/T", "/F"])
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .creation_flags(CREATE_NO_WINDOW)
        .status();
}

/// Kill-on-close Windows Job Object wrapping a job's direct child and every
/// descendant it spawns after assignment. Dropping the wrapper closes the
/// last job handle, which terminates every process still assigned to it.
#[cfg(windows)]
mod windows_job {
    use std::os::windows::io::AsRawHandle;
    use std::process::Child;

    pub(super) struct JobObject {
        _job: win32job::Job,
    }

    impl JobObject {
        /// Creates a kill-on-close job and assigns `child` to it. Returns
        /// `None` when the OS refuses assignment (for example a restricted
        /// parent job); callers then fall back to `taskkill /T`.
        pub(super) fn contain(child: &Child) -> Option<Self> {
            let job = win32job::Job::create().ok()?;
            let mut info = job.query_extended_limit_info().ok()?;
            info.limit_kill_on_job_close();
            job.set_extended_limit_info(&info).ok()?;
            job.assign_process(child.as_raw_handle() as isize).ok()?;
            Some(Self { _job: job })
        }
    }
}

/// OS-level containment for the processes started by one job.
struct ProcessTree {
    #[cfg(unix)]
    pid: u32,
    #[cfg(unix)]
    killed: bool,
    #[cfg(windows)]
    job: Option<windows_job::JobObject>,
}

impl ProcessTree {
    fn new(child: &Child) -> Self {
        #[cfg(unix)]
        {
            Self {
                pid: child.id(),
                killed: false,
            }
        }
        #[cfg(windows)]
        {
            Self {
                job: windows_job::JobObject::contain(child),
            }
        }
    }

    /// Kills the direct child and every descendant currently reachable.
    /// The caller still reaps the direct child with `Child::wait`.
    fn kill(&mut self, child: &mut Child) {
        #[cfg(windows)]
        {
            // The direct child is still alive here, so `taskkill /T` can walk
            // its descendants even if one was spawned before the job
            // assignment or if Job Object assignment failed.
            kill_windows_tree(child.id());
        }
        self.terminate_tree();
        let _ = child.kill();
    }

    /// Terminates descendants that outlived the direct child and releases the
    /// containment handle. Called before joining output readers so a lingering
    /// descendant cannot keep the stdout/stderr pipes open indefinitely.
    fn cleanup(&mut self) {
        self.terminate_tree();
    }

    fn terminate_tree(&mut self) {
        #[cfg(unix)]
        {
            if !self.killed {
                kill_unix_process_group(self.pid);
                self.killed = true;
            }
        }
        #[cfg(windows)]
        {
            // Closing the last Job Object handle with KILL_ON_JOB_CLOSE
            // terminates every process still assigned to the job.
            self.job.take();
        }
    }
}

/// Executes one accepted job and returns its result. Runs on a per-job thread.
#[allow(clippy::too_many_arguments)]
fn execute_job(
    job_id: String,
    spec: JobSpec,
    worker_id: String,
    work_dir: PathBuf,
    max_output_bytes: usize,
    cancel: Arc<AtomicBool>,
    channel: Arc<SecureChannel>,
) -> JobResult {
    let _ = worker_id; // reserved for future environment/reporting hooks
    let started = Instant::now();
    let mut result = JobResult {
        job_id: job_id.clone(),
        exit_code: None,
        duration_ms: 0,
        timed_out: false,
        output_truncated: false,
        error: None,
    };

    let scratch = match create_scratch_dir(&work_dir, &job_id) {
        Ok(dir) => dir,
        Err(reason) => {
            result.error = Some(reason);
            result.duration_ms = elapsed_ms(started);
            return result;
        }
    };

    let mut command = Command::new(&spec.program);
    command.args(&spec.args).current_dir(&scratch).env_clear();
    for key in INHERITED_ENV_VARS {
        if let Some(value) = std::env::var_os(key) {
            command.env(key, value);
        }
    }
    for (key, value) in &spec.env {
        command.env(key, value);
    }
    command
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        command.creation_flags(CREATE_NO_WINDOW);
    }
    #[cfg(unix)]
    {
        use std::os::unix::process::CommandExt;
        // Run the job as its own process group leader so timeout, cancel and
        // completion cleanup can terminate the whole tree, including
        // descendants that inherited the stdout/stderr pipes.
        command.process_group(0);
    }

    let mut child = match command.spawn() {
        Ok(child) => child,
        Err(err) => {
            let _ = std::fs::remove_dir_all(&scratch);
            result.error = Some(format!("failed to spawn `{}`: {err}", spec.program));
            result.duration_ms = elapsed_ms(started);
            return result;
        }
    };
    let mut tree = ProcessTree::new(&child);

    let budget = Arc::new(OutputBudget::new(max_output_bytes));
    let chunk_size = channel.max_output_chunk_len();
    let stdout_reader = child.stdout.take().map(|stdout| {
        spawn_output_reader(
            stdout,
            OutputStream::Stdout,
            Arc::clone(&channel),
            job_id.clone(),
            Arc::clone(&budget),
            chunk_size,
        )
    });
    let stderr_reader = child.stderr.take().map(|stderr| {
        spawn_output_reader(
            stderr,
            OutputStream::Stderr,
            Arc::clone(&channel),
            job_id.clone(),
            Arc::clone(&budget),
            chunk_size,
        )
    });
    let stdout_handle = match stdout_reader {
        Some(Ok(handle)) => Some(handle),
        Some(Err(err)) => {
            tree.kill(&mut child);
            let _ = child.wait();
            tree.cleanup();
            let _ = std::fs::remove_dir_all(&scratch);
            result.error = Some(format!("failed to start stdout reader thread: {err}"));
            result.duration_ms = elapsed_ms(started);
            return result;
        }
        None => None,
    };
    let stderr_handle = match stderr_reader {
        Some(Ok(handle)) => Some(handle),
        Some(Err(err)) => {
            tree.kill(&mut child);
            let _ = child.wait();
            tree.cleanup();
            if let Some(handle) = stdout_handle {
                let _ = handle.join();
            }
            let _ = std::fs::remove_dir_all(&scratch);
            result.error = Some(format!("failed to start stderr reader thread: {err}"));
            result.duration_ms = elapsed_ms(started);
            return result;
        }
        None => None,
    };

    let timeout = Duration::from_millis(spec.timeout_ms);
    let deadline = started
        .checked_add(timeout)
        .unwrap_or_else(|| started + Duration::from_secs(24 * 60 * 60));
    let mut exit_code = None;
    let mut timed_out = false;
    let mut cancelled = false;
    let mut wait_error: Option<String> = None;

    loop {
        match child.try_wait() {
            Ok(Some(status)) => {
                exit_code = status.code();
                break;
            }
            Ok(None) => {
                if cancel.load(Ordering::SeqCst) {
                    cancelled = true;
                    tree.kill(&mut child);
                    match child.wait() {
                        Ok(status) => exit_code = status.code(),
                        Err(err) => {
                            wait_error = Some(format!("failed to wait after cancelling job: {err}"))
                        }
                    }
                    break;
                }
                if Instant::now() >= deadline {
                    timed_out = true;
                    tree.kill(&mut child);
                    match child.wait() {
                        Ok(status) => exit_code = status.code(),
                        Err(err) => {
                            wait_error = Some(format!("failed to wait after timeout kill: {err}"))
                        }
                    }
                    break;
                }
                thread::sleep(JOB_POLL_INTERVAL);
            }
            Err(err) => {
                wait_error = Some(format!("failed to poll job process: {err}"));
                tree.kill(&mut child);
                let _ = child.wait();
                break;
            }
        }
    }

    // Terminate any descendant that outlived the direct child before joining
    // the output readers: an inherited stdout/stderr pipe held open by a
    // background descendant would otherwise block the readers (and therefore
    // JobFinished) until that descendant exits. Readers then see EOF and every
    // chunk is sent before JobFinished.
    tree.cleanup();
    if let Some(handle) = stdout_handle {
        let _ = handle.join();
    }
    if let Some(handle) = stderr_handle {
        let _ = handle.join();
    }
    let _ = std::fs::remove_dir_all(&scratch);

    result.exit_code = exit_code;
    result.timed_out = timed_out;
    result.output_truncated = budget.is_truncated();
    result.duration_ms = elapsed_ms(started);
    result.error = if let Some(err) = wait_error {
        Some(err)
    } else if timed_out {
        Some(format!("job timed out after {} ms", spec.timeout_ms))
    } else if cancelled {
        Some("job cancelled: worker is stopping".to_string())
    } else {
        None
    };
    result
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::crypto::derive_psk;
    use crate::protocol::{ClientMessage, ServerMessage};
    use crate::StaticKey;
    use std::net::TcpListener;

    fn sample_assignment(role: WorkerRole) -> JobAssignment {
        JobAssignment {
            job_id: "job-test-1".to_string(),
            role,
            program: "echo".to_string(),
            args: vec!["hi".to_string()],
            env: BTreeMap::new(),
            timeout_ms: 1000,
        }
    }

    #[test]
    fn role_mismatch_and_busy_are_rejected_worker_side() {
        let assignment = sample_assignment(WorkerRole::Publish);
        let err =
            validate_assignment_for_worker(&[WorkerRole::Compile], false, &assignment).unwrap_err();
        assert!(err.contains("does not provide the `publish` role"), "{err}");
        assert!(validate_assignment_for_worker(
            &[WorkerRole::Compile, WorkerRole::Publish],
            false,
            &assignment
        )
        .is_ok());
        let busy =
            validate_assignment_for_worker(&[WorkerRole::Publish], true, &assignment).unwrap_err();
        assert!(busy.contains("already executing"), "{busy}");
    }

    #[test]
    fn empty_program_and_bad_ids_are_rejected_worker_side() {
        let mut assignment = sample_assignment(WorkerRole::Compile);
        assignment.program = "   ".to_string();
        let err =
            validate_assignment_for_worker(&[WorkerRole::Compile], false, &assignment).unwrap_err();
        assert!(err.contains("program must not be empty"), "{err}");

        let mut assignment = sample_assignment(WorkerRole::Compile);
        assignment.job_id = "bad id/with spaces".to_string();
        let err =
            validate_assignment_for_worker(&[WorkerRole::Compile], false, &assignment).unwrap_err();
        assert!(err.contains("invalid job id"), "{err}");
    }

    #[test]
    fn output_budget_truncates_and_tracks_bytes() {
        let budget = OutputBudget::new(10);
        assert_eq!(budget.take(4), 4);
        assert!(!budget.is_truncated());
        assert_eq!(budget.take(8), 6);
        assert!(budget.is_truncated());
        assert_eq!(budget.take(8), 0);
        assert!(budget.is_truncated());
    }

    #[test]
    fn worker_honors_negotiated_heartbeat_interval_for_liveness() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let code = crate::crypto::try_generate_pairing_code().unwrap();
        let psk = derive_psk(&crate::crypto::normalize_pairing_code(&code));
        let server_identity = StaticKey::generate().unwrap();
        let (pong_tx, pong_rx) = std::sync::mpsc::channel::<u64>();
        let fake_server = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            stream.set_nodelay(true).unwrap();
            let hs = protocol::server_handshake(
                &mut stream,
                &server_identity,
                &psk,
                Duration::from_secs(2),
            )
            .unwrap();
            let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap();
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            let register = channel.recv::<ClientMessage>().unwrap();
            let ClientMessage::Register(reg) = register else {
                panic!("expected register");
            };
            channel
                .send(&ServerMessage::Welcome {
                    worker_id: reg.worker_id.clone(),
                    heartbeat_interval_ms: 200,
                })
                .unwrap();
            // Longer than the worker's configured server_timeout (40 ms), but
            // well within two negotiated heartbeat intervals (400 ms).
            thread::sleep(Duration::from_millis(120));
            let _ = channel.send(&ServerMessage::Ping { nonce: 7 });
            let nonce = match channel.recv::<ClientMessage>() {
                Ok(ClientMessage::Pong { nonce }) => nonce,
                _ => 0,
            };
            let _ = pong_tx.send(nonce);
        });

        let work_dir = std::env::temp_dir()
            .join("fastci-worker-net-unit-tests")
            .join(format!("heartbeat-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&work_dir);
        let mut config = WorkerConfig::new(
            addr,
            code,
            "heartbeat-worker",
            vec![WorkerRole::Compile],
            &work_dir,
        )
        .unwrap();
        config.poll_interval = Duration::from_millis(5);
        config.io_timeout = Duration::from_secs(2);
        config.handshake_timeout = Duration::from_secs(2);
        config.server_timeout = Duration::from_millis(40);
        let stop = Arc::new(AtomicBool::new(false));
        let thread_stop = Arc::clone(&stop);
        let config_clone = config.clone();
        let worker = thread::spawn(move || {
            let _ = run_worker_session(&config_clone, thread_stop);
        });
        let nonce = pong_rx
            .recv_timeout(Duration::from_secs(3))
            .expect("worker did not answer ping after negotiated heartbeat interval");
        stop.store(true, Ordering::SeqCst);
        let _ = worker.join();
        let _ = fake_server.join();
        let _ = std::fs::remove_dir_all(&work_dir);
        assert_eq!(nonce, 7);
    }

    #[test]
    fn worker_refuses_a_job_it_has_no_role_for_over_the_wire() {
        // Fake controller: completes the Noise handshake, registers the worker,
        // then deliberately sends a Publish job to a Compile-only worker and
        // expects a JobRejected message back.
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let code = crate::crypto::try_generate_pairing_code().unwrap();
        let psk = derive_psk(&crate::crypto::normalize_pairing_code(&code));
        let server_identity = StaticKey::generate().unwrap();

        let fake_server = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            stream.set_nodelay(true).unwrap();
            let hs = protocol::server_handshake(
                &mut stream,
                &server_identity,
                &psk,
                Duration::from_secs(2),
            )
            .unwrap();
            let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap();
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            let register = channel.recv::<ClientMessage>().unwrap();
            let ClientMessage::Register(reg) = register else {
                panic!("expected register");
            };
            channel
                .send(&ServerMessage::Welcome {
                    worker_id: reg.worker_id.clone(),
                    heartbeat_interval_ms: 50,
                })
                .unwrap();
            let job = JobAssignment {
                job_id: "job-wrong-role-1".to_string(),
                role: WorkerRole::Publish,
                program: "echo".to_string(),
                args: vec!["nope".to_string()],
                env: BTreeMap::new(),
                timeout_ms: 1000,
            };
            channel.send(&ServerMessage::Job(job)).unwrap();
            channel.recv::<ClientMessage>().unwrap()
        });

        let work_dir = std::env::temp_dir()
            .join("fastci-worker-net-unit-tests")
            .join(format!("role-refusal-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&work_dir);
        let mut config = WorkerConfig::new(
            addr,
            code,
            "compile-only",
            vec![WorkerRole::Compile],
            &work_dir,
        )
        .unwrap();
        config.poll_interval = Duration::from_millis(5);
        config.io_timeout = Duration::from_secs(2);
        config.handshake_timeout = Duration::from_secs(2);
        config.server_timeout = Duration::from_secs(2);
        config.capabilities = vec!["rust".to_string()];
        // Run the real worker session against the fake controller and stop it
        // once the controller has received the refusal.
        let stop = Arc::new(AtomicBool::new(false));
        let thread_stop = Arc::clone(&stop);
        let config_clone = config.clone();
        let worker = thread::spawn(move || {
            let _ = run_worker_session(&config_clone, thread_stop);
        });
        let reply = fake_server.join().unwrap();
        stop.store(true, Ordering::SeqCst);
        let _ = worker.join();
        let _ = std::fs::remove_dir_all(&work_dir);
        match reply {
            ClientMessage::JobRejected { job_id, reason } => {
                assert_eq!(job_id, "job-wrong-role-1");
                assert!(
                    reason.contains("does not provide the `publish` role"),
                    "{reason}"
                );
            }
            other => panic!("expected JobRejected, got {other:?}"),
        }
    }
}
