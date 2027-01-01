//! Controller side: accepts workers, tracks them and dispatches jobs.

use std::collections::HashMap;
use std::fmt;
use std::net::{Shutdown, SocketAddr, TcpListener, TcpStream};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::mpsc::{self, Receiver, Sender};
use std::sync::{Arc, Condvar, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use crate::crypto::{
    derive_psk, fingerprint_for_public_key, normalize_pairing_code, try_generate_pairing_code,
    ServerIdentity,
};
use crate::error::{Error, Result};
use crate::lock;
use crate::protocol::{
    self, ClientMessage, SecureChannel, ServerMessage, MAX_FRAME_LEN, MAX_TRANSPORT_FRAME_LEN,
    MIN_FRAME_LEN,
};
use crate::types::{
    now_ms, CurrentJob, JobAssignment, JobResult, JobSpec, ServerEvent, WorkerSnapshot,
};

/// Recommended default listen address for the controller on a LAN.
pub const DEFAULT_SERVER_BIND: &str = "0.0.0.0:8788";
/// Default maximum output relayed per job (4 MiB across stdout + stderr).
pub const DEFAULT_MAX_JOB_OUTPUT_BYTES: usize = 4 * 1024 * 1024;
/// Upper bound for `ServerConfig::max_job_output_bytes` and `WorkerConfig::max_output_bytes`.
pub const MAX_JOB_OUTPUT_BYTES_LIMIT: usize = 64 * 1024 * 1024;

const DEFAULT_HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(5);
const DEFAULT_REGISTRATION_TIMEOUT: Duration = Duration::from_secs(5);
const DEFAULT_HEARTBEAT_INTERVAL: Duration = Duration::from_secs(5);
const DEFAULT_WORKER_TIMEOUT: Duration = Duration::from_secs(20);
const DEFAULT_WRITE_TIMEOUT: Duration = Duration::from_secs(15);
const MAX_CONFIG_DURATION: Duration = Duration::from_secs(24 * 60 * 60);
const MAX_REASON_CHARS: usize = 512;
/// Minimum budget charged per relayed `JobOutput` frame. Bounding frames as
/// well as payload bytes prevents floods of tiny/empty chunks from producing
/// unbounded server events within `max_job_output_bytes`.
const JOB_OUTPUT_FRAME_OVERHEAD: usize = 64;
/// While idle the accept loop sleeps this long between non-blocking accept
/// attempts, which lets `stop()` join it promptly on every platform/address.
const ACCEPT_POLL_INTERVAL: Duration = Duration::from_millis(15);

/// Configuration for [`Server::start`].
#[derive(Clone)]
pub struct ServerConfig {
    /// Address to bind. Use port `0` for an ephemeral port in tests, or
    /// [`DEFAULT_SERVER_BIND`] / [`ServerConfig::recommended`] on a LAN.
    pub bind_addr: SocketAddr,
    /// Persistent controller static identity (see [`ServerIdentity::load_or_create`]).
    pub identity: ServerIdentity,
    /// Total deadline for the Noise handshake of one connection.
    pub handshake_timeout: Duration,
    /// How long a freshly authenticated connection may take to send `Register`.
    pub registration_timeout: Duration,
    /// Interval at which the controller sends `Ping` frames.
    pub heartbeat_interval: Duration,
    /// A worker that sends nothing for this long is disconnected. Must be
    /// greater than `heartbeat_interval`.
    pub worker_timeout: Duration,
    /// Socket write timeout for authenticated frames.
    pub write_timeout: Duration,
    /// Maximum accepted wire frame size (clamped by the protocol's 1 MiB ceiling).
    pub max_frame_len: usize,
    /// Maximum stdout+stderr budget relayed per job (each relayed frame also
    /// charges a small fixed overhead); excess chunks are dropped and the job
    /// is flagged with `output_truncated`.
    pub max_job_output_bytes: usize,
}

impl fmt::Debug for ServerConfig {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("ServerConfig")
            .field("bind_addr", &self.bind_addr)
            .field("identity", &self.identity)
            .field("handshake_timeout", &self.handshake_timeout)
            .field("registration_timeout", &self.registration_timeout)
            .field("heartbeat_interval", &self.heartbeat_interval)
            .field("worker_timeout", &self.worker_timeout)
            .field("write_timeout", &self.write_timeout)
            .field("max_frame_len", &self.max_frame_len)
            .field("max_job_output_bytes", &self.max_job_output_bytes)
            .finish()
    }
}

impl ServerConfig {
    /// Creates a configuration with production-friendly defaults.
    ///
    /// Defaults: 5s handshake/registration timeouts, 5s heartbeat interval,
    /// 20s worker timeout, 15s write timeout, 1 MiB frame ceiling and a 4 MiB
    /// per-job output budget.
    pub fn new(bind_addr: SocketAddr, identity: ServerIdentity) -> Self {
        Self {
            bind_addr,
            identity,
            handshake_timeout: DEFAULT_HANDSHAKE_TIMEOUT,
            registration_timeout: DEFAULT_REGISTRATION_TIMEOUT,
            heartbeat_interval: DEFAULT_HEARTBEAT_INTERVAL,
            worker_timeout: DEFAULT_WORKER_TIMEOUT,
            write_timeout: DEFAULT_WRITE_TIMEOUT,
            max_frame_len: MAX_FRAME_LEN,
            max_job_output_bytes: DEFAULT_MAX_JOB_OUTPUT_BYTES,
        }
    }

    /// Configuration listening on `0.0.0.0:8788`.
    pub fn recommended(identity: ServerIdentity) -> Self {
        let addr: SocketAddr = DEFAULT_SERVER_BIND
            .parse()
            .expect("DEFAULT_SERVER_BIND is a valid socket address");
        Self::new(addr, identity)
    }

    fn validate(&self) -> Result<()> {
        validate_duration("handshake_timeout", self.handshake_timeout)?;
        validate_duration("registration_timeout", self.registration_timeout)?;
        validate_duration("heartbeat_interval", self.heartbeat_interval)?;
        if self.heartbeat_interval < Duration::from_millis(1) {
            return Err(Error::InvalidConfig(
                "heartbeat_interval must be at least 1 ms".to_string(),
            ));
        }
        validate_duration("worker_timeout", self.worker_timeout)?;
        if self.worker_timeout <= self.heartbeat_interval {
            return Err(Error::InvalidConfig(
                "worker_timeout must be greater than heartbeat_interval".to_string(),
            ));
        }
        validate_duration("write_timeout", self.write_timeout)?;
        if !(MIN_FRAME_LEN..=MAX_FRAME_LEN).contains(&self.max_frame_len) {
            return Err(Error::InvalidConfig(format!(
                "max_frame_len must be between {MIN_FRAME_LEN} and {MAX_FRAME_LEN} bytes"
            )));
        }
        if self.max_job_output_bytes == 0 || self.max_job_output_bytes > MAX_JOB_OUTPUT_BYTES_LIMIT
        {
            return Err(Error::InvalidConfig(format!(
                "max_job_output_bytes must be between 1 and {MAX_JOB_OUTPUT_BYTES_LIMIT}"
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

fn duration_millis(value: Duration) -> u64 {
    value.as_millis().min(u64::MAX as u128) as u64
}

struct PairingState {
    code: String,
    psk: [u8; 32],
}

impl PairingState {
    fn generate() -> Result<Self> {
        let code = try_generate_pairing_code()?;
        let normalized = normalize_pairing_code(&code);
        Ok(Self {
            code,
            psk: derive_psk(&normalized),
        })
    }
}

struct WorkerEntry {
    /// Unique per connection so cleanup/messages from an older connection
    /// with the same reusable `worker_id` can never touch a newer one.
    registration_id: u64,
    snapshot: WorkerSnapshot,
    channel: Arc<SecureChannel>,
    last_seen_instant: Instant,
    current_output_bytes: usize,
    output_truncated: bool,
}

struct ServerInner {
    config: ServerConfig,
    running: AtomicBool,
    pairing: Mutex<PairingState>,
    event_tx: Mutex<Sender<ServerEvent>>,
    workers: Mutex<HashMap<String, WorkerEntry>>,
    registration_lock: Mutex<()>,
    active_streams: Mutex<HashMap<u64, TcpStream>>,
    next_stream_id: AtomicU64,
    next_registration_id: AtomicU64,
    conn_handles: Mutex<Vec<JoinHandle<()>>>,
    next_job_counter: AtomicU64,
    next_ping_nonce: AtomicU64,
    wait_lock: Mutex<()>,
    stop_cv: Condvar,
}

impl ServerInner {
    fn emit(&self, event: ServerEvent) {
        let _ = lock(&self.event_tx).send(event);
    }

    fn is_registered(&self, worker_id: &str) -> bool {
        lock(&self.workers).contains_key(worker_id)
    }

    fn is_registration_active(&self, worker_id: &str, registration_id: u64) -> bool {
        lock(&self.workers)
            .get(worker_id)
            .is_some_and(|entry| entry.registration_id == registration_id)
    }

    /// Registers a raw stream clone so `stop()` can shut it down and wake any
    /// blocked handshake/registration/transport read. Returns `None` if the
    /// server is already stopping.
    fn track_stream(self: &Arc<Self>, stream: &TcpStream) -> Option<StreamRegistration> {
        let id = self.next_stream_id.fetch_add(1, Ordering::Relaxed);
        let clone = stream.try_clone().ok()?;
        let mut streams = lock(&self.active_streams);
        if !self.running.load(Ordering::SeqCst) {
            let _ = clone.shutdown(Shutdown::Both);
            return None;
        }
        streams.insert(id, clone);
        Some(StreamRegistration {
            inner: Arc::clone(self),
            id,
        })
    }
}

struct StreamRegistration {
    inner: Arc<ServerInner>,
    id: u64,
}

impl Drop for StreamRegistration {
    fn drop(&mut self) {
        lock(&self.inner.active_streams).remove(&self.id);
    }
}

struct ServerThreads {
    accept: JoinHandle<()>,
    monitor: JoinHandle<()>,
}

/// Compile-time proof that `Server` can be kept in shared application state
/// (for example a GPUI app model) and used from multiple threads.
#[allow(dead_code)]
fn _assert_server_is_send_sync() {
    fn assert_send_sync<T: Send + Sync>() {}
    assert_send_sync::<Server>();
    assert_send_sync::<ServerConfig>();
    assert_send_sync::<ServerEvent>();
}

/// A running controller server.
///
/// Drop or [`Server::stop`] terminates the accept loop, the heartbeat/reaper
/// loop and all connection threads cleanly. Events are delivered on the
/// [`Receiver`] returned by [`Server::start`].
pub struct Server {
    inner: Arc<ServerInner>,
    threads: Mutex<Option<ServerThreads>>,
    local_addr: SocketAddr,
}

impl fmt::Debug for Server {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Server")
            .field("local_addr", &self.local_addr)
            .field("running", &self.is_running())
            .field("fingerprint", &self.fingerprint())
            .finish()
    }
}

impl Server {
    /// Binds the configured address and starts the accept, monitor and
    /// per-connection threads.
    ///
    /// On success the bound address is available through [`Server::local_addr`]
    /// (important when binding port `0`). The returned receiver is the only
    /// event consumer; poll it with `try_recv`/`recv_timeout` from the UI or a
    /// background thread.
    pub fn start(config: ServerConfig) -> Result<(Self, Receiver<ServerEvent>)> {
        config.validate()?;
        let listener = TcpListener::bind(config.bind_addr)?;
        listener.set_nonblocking(true)?;
        let local_addr = listener.local_addr()?;
        let pairing = PairingState::generate()?;
        let (event_tx, event_rx) = mpsc::channel();
        let inner = Arc::new(ServerInner {
            config,
            running: AtomicBool::new(true),
            pairing: Mutex::new(pairing),
            event_tx: Mutex::new(event_tx),
            workers: Mutex::new(HashMap::new()),
            registration_lock: Mutex::new(()),
            active_streams: Mutex::new(HashMap::new()),
            next_stream_id: AtomicU64::new(1),
            next_registration_id: AtomicU64::new(1),
            conn_handles: Mutex::new(Vec::new()),
            next_job_counter: AtomicU64::new(1),
            next_ping_nonce: AtomicU64::new(1),
            wait_lock: Mutex::new(()),
            stop_cv: Condvar::new(),
        });

        let monitor_inner = Arc::clone(&inner);
        let monitor = thread::Builder::new()
            .name("worker-net-monitor".to_string())
            .spawn(move || monitor_loop(monitor_inner))?;

        let accept_inner = Arc::clone(&inner);
        let accept = match thread::Builder::new()
            .name("worker-net-accept".to_string())
            .spawn(move || accept_loop(accept_inner, listener))
        {
            Ok(handle) => handle,
            Err(err) => {
                signal_stop(&inner);
                let _ = monitor.join();
                return Err(Error::Io(err));
            }
        };

        let server = Self {
            inner,
            threads: Mutex::new(Some(ServerThreads { accept, monitor })),
            local_addr,
        };
        Ok((server, event_rx))
    }

    /// The address the listener is bound to.
    pub fn local_addr(&self) -> SocketAddr {
        self.local_addr
    }

    /// `true` until [`Server::stop`] is called.
    pub fn is_running(&self) -> bool {
        self.inner.running.load(Ordering::SeqCst)
    }

    /// The currently active pairing code (formatted and grouped).
    pub fn pairing_code(&self) -> String {
        lock(&self.inner.pairing).code.clone()
    }

    /// Rotates the pairing code and returns the new formatted code.
    ///
    /// The old code stops working for new handshakes immediately; already
    /// authenticated workers stay connected. A [`ServerEvent::PairingCodeRotated`]
    /// event is emitted.
    pub fn rotate_pairing_code(&self) -> Result<String> {
        let new_state = PairingState::generate()?;
        let code = new_state.code.clone();
        {
            let mut pairing = lock(&self.inner.pairing);
            *pairing = new_state;
        }
        self.inner.emit(ServerEvent::PairingCodeRotated {
            pairing_code: code.clone(),
        });
        Ok(code)
    }

    /// Grouped fingerprint of the controller's static key.
    pub fn fingerprint(&self) -> String {
        self.inner.config.identity.fingerprint()
    }

    /// Full public key hex of the controller's static key.
    pub fn public_key_hex(&self) -> String {
        self.inner.config.identity.public_key_hex()
    }

    /// Returns a deterministic snapshot of every connected worker (sorted by
    /// name, then id).
    pub fn workers(&self) -> Vec<WorkerSnapshot> {
        let mut workers: Vec<WorkerSnapshot> = lock(&self.inner.workers)
            .values()
            .map(|entry| entry.snapshot.clone())
            .collect();
        workers.sort_by(|a, b| a.name.cmp(&b.name).then_with(|| a.id.cmp(&b.id)));
        workers
    }

    /// Returns a snapshot of one connected worker.
    pub fn worker(&self, worker_id: &str) -> Option<WorkerSnapshot> {
        lock(&self.inner.workers)
            .get(worker_id)
            .map(|entry| entry.snapshot.clone())
    }

    /// Dispatches a job to a specific worker.
    ///
    /// Fails without sending anything if the worker is unknown, does not have
    /// the job's role, or is already busy. On success the controller assigns a
    /// job id, marks the worker busy, emits `JobStarted`/`WorkerUpdated`, and
    /// returns the job id.
    pub fn dispatch_job(&self, worker_id: &str, spec: JobSpec) -> Result<String> {
        self.dispatch(Some(worker_id), spec)
    }

    /// Dispatches a job to an idle worker that advertises the job's role.
    ///
    /// When several workers are eligible, the longest-connected one (smallest
    /// `connected_at_ms`, id as tie-breaker) is chosen. Returns
    /// [`Error::NoEligibleWorker`] if none is idle with that role.
    pub fn dispatch_to_idle(&self, spec: JobSpec) -> Result<String> {
        self.dispatch(None, spec)
    }

    fn dispatch(&self, target: Option<&str>, spec: JobSpec) -> Result<String> {
        if !self.inner.running.load(Ordering::SeqCst) {
            return Err(Error::ServerStopped);
        }
        spec.validate()?;

        let job_id = format!(
            "job-{:x}",
            self.inner.next_job_counter.fetch_add(1, Ordering::Relaxed)
        );
        let message = ServerMessage::Job(JobAssignment {
            job_id: job_id.clone(),
            role: spec.role,
            program: spec.program.clone(),
            args: spec.args.clone(),
            env: spec.env.clone(),
            timeout_ms: spec.timeout_ms,
        });

        // Reject an over-sized job before touching worker state or emitting events.
        let serialized_len = serde_json::to_vec(&message)?.len();
        let needed = serialized_len.saturating_add(1 + 16);
        let effective_limit = self.inner.config.max_frame_len.min(MAX_TRANSPORT_FRAME_LEN);
        if needed > effective_limit {
            return Err(Error::FrameTooLarge {
                len: needed,
                max: effective_limit,
            });
        }

        let (worker_id, registration_id, channel) = {
            // Hold the workers lock while reserving and emitting the start
            // events so a fast JobFinished cannot be emitted before JobStarted.
            let mut workers = lock(&self.inner.workers);
            let worker_id = match target {
                Some(id) => {
                    let entry = workers
                        .get(id)
                        .ok_or_else(|| Error::WorkerNotConnected(id.to_string()))?;
                    if !entry.snapshot.roles.contains(&spec.role) {
                        return Err(Error::RoleMismatch {
                            worker_id: id.to_string(),
                            role: spec.role,
                        });
                    }
                    if entry.snapshot.busy || entry.snapshot.current_job.is_some() {
                        return Err(Error::WorkerBusy {
                            worker_id: id.to_string(),
                        });
                    }
                    id.to_string()
                }
                None => {
                    let mut candidates: Vec<(u64, String)> = workers
                        .values()
                        .filter(|entry| {
                            !entry.snapshot.busy
                                && entry.snapshot.current_job.is_none()
                                && entry.snapshot.roles.contains(&spec.role)
                        })
                        .map(|entry| (entry.snapshot.connected_at_ms, entry.snapshot.id.clone()))
                        .collect();
                    candidates.sort();
                    candidates
                        .into_iter()
                        .next()
                        .map(|(_, id)| id)
                        .ok_or(Error::NoEligibleWorker(spec.role))?
                }
            };

            let entry = workers
                .get_mut(&worker_id)
                .expect("selected worker exists while the workers lock is held");
            entry.snapshot.busy = true;
            entry.snapshot.current_job = Some(CurrentJob {
                job_id: job_id.clone(),
                role: spec.role,
                program: spec.program.clone(),
                started_at_ms: now_ms(),
            });
            entry.current_output_bytes = 0;
            entry.output_truncated = false;

            self.inner.emit(ServerEvent::JobStarted {
                job_id: job_id.clone(),
                worker_id: worker_id.clone(),
                role: spec.role,
                program: spec.program.clone(),
            });
            self.inner.emit(ServerEvent::WorkerUpdated {
                worker: entry.snapshot.clone(),
            });
            (
                worker_id,
                entry.registration_id,
                Arc::clone(&entry.channel),
            )
        };

        if let Err(err) = channel.send(&message) {
            remove_worker(
                &self.inner,
                &worker_id,
                registration_id,
                &format!("job dispatch failed: {err}"),
            );
            return Err(err);
        }
        Ok(job_id)
    }

    /// Stops accepting connections, wakes and joins every thread, and shuts
    /// down all worker sockets. Safe to call more than once and also called by
    /// `Drop`.
    pub fn stop(&self) {
        let Some(threads) = lock(&self.threads).take() else {
            return;
        };
        signal_stop(&self.inner);

        // The accept loop polls with a short sleep, so it exits promptly even
        // for listeners bound to addresses that are not loopback.
        // No new connection threads can be spawned once it has exited.
        let _ = threads.accept.join();

        // Shut down every tracked socket (handshake, registration or transport).
        let streams: Vec<TcpStream> = lock(&self.inner.active_streams)
            .values()
            .filter_map(|stream| stream.try_clone().ok())
            .collect();
        for stream in streams {
            let _ = stream.shutdown(Shutdown::Both);
        }
        let _ = threads.monitor.join();

        let conn_handles: Vec<JoinHandle<()>> = {
            let mut handles = lock(&self.inner.conn_handles);
            std::mem::take(&mut *handles)
        };
        for handle in conn_handles {
            let _ = handle.join();
        }
    }
}

impl Drop for Server {
    fn drop(&mut self) {
        self.stop();
    }
}

/// Sets the running flag to `false` and wakes the monitor thread without a
/// lost-wakeup race: the monitor checks the flag while holding `wait_lock`
/// before sleeping on `stop_cv`, and this function takes the same lock around
/// `notify_all`.
fn signal_stop(inner: &ServerInner) {
    inner.running.store(false, Ordering::SeqCst);
    let _guard = lock(&inner.wait_lock);
    inner.stop_cv.notify_all();
}

fn accept_loop(inner: Arc<ServerInner>, listener: TcpListener) {
    while inner.running.load(Ordering::SeqCst) {
        match listener.accept() {
            Ok((stream, peer)) => {
                if !inner.running.load(Ordering::SeqCst) {
                    let _ = stream.shutdown(Shutdown::Both);
                    break;
                }
                // Accepted sockets must be blocking: the listener is non-blocking
                // only so the accept loop can honor stop() without a wake connect.
                if stream.set_nonblocking(false).is_err() {
                    continue;
                }
                let connection_inner = Arc::clone(&inner);
                match thread::Builder::new()
                    .name(format!("worker-net-conn-{peer}"))
                    .spawn(move || handle_connection(connection_inner, stream, peer))
                {
                    Ok(handle) => {
                        lock(&inner.conn_handles).push(handle);
                        prune_finished_handles(&inner);
                    }
                    Err(_) => {
                        // Thread creation failed; drop the stream rather than
                        // leaking it or spinning. The accept loop keeps running.
                    }
                }
            }
            Err(err) => {
                if !inner.running.load(Ordering::SeqCst) {
                    break;
                }
                // WouldBlock is the normal idle state of the non-blocking
                // listener; other errors (for example descriptor exhaustion)
                // get a slightly shorter backoff. Neither path busy-spins.
                let delay = if err.kind() == std::io::ErrorKind::WouldBlock {
                    ACCEPT_POLL_INTERVAL
                } else {
                    Duration::from_millis(10)
                };
                thread::sleep(delay);
            }
        }
    }
}

fn prune_finished_handles(inner: &ServerInner) {
    let finished: Vec<JoinHandle<()>> = {
        let mut handles = lock(&inner.conn_handles);
        let mut keep = Vec::with_capacity(handles.len());
        let mut done = Vec::new();
        for handle in handles.drain(..) {
            if handle.is_finished() {
                done.push(handle);
            } else {
                keep.push(handle);
            }
        }
        *handles = keep;
        done
    };
    for handle in finished {
        let _ = handle.join();
    }
}

fn monitor_loop(inner: Arc<ServerInner>) {
    while inner.running.load(Ordering::SeqCst) {
        {
            // Check the stop flag while holding wait_lock and wait on the
            // condvar from that locked state; signal_stop takes wait_lock
            // around notify_all, so a stop cannot be lost between check and wait.
            let guard = lock(&inner.wait_lock);
            if !inner.running.load(Ordering::SeqCst) {
                break;
            }
            let _ = inner
                .stop_cv
                .wait_timeout(guard, inner.config.heartbeat_interval);
        }
        if !inner.running.load(Ordering::SeqCst) {
            break;
        }
        monitor_tick(&inner);
        prune_finished_handles(&inner);
    }
}

fn monitor_tick(inner: &Arc<ServerInner>) {
    // Reap workers that have been silent for too long.
    let expired: Vec<(String, u64)> = {
        let workers = lock(&inner.workers);
        workers
            .iter()
            .filter(|(_, entry)| entry.last_seen_instant.elapsed() > inner.config.worker_timeout)
            .map(|(id, entry)| (id.clone(), entry.registration_id))
            .collect()
    };
    for (worker_id, registration_id) in expired {
        remove_worker(inner, &worker_id, registration_id, "heartbeat timed out");
    }

    // Send a ping to every remaining worker. Do not hold the workers lock
    // while writing to sockets.
    let targets: Vec<(String, u64, Arc<SecureChannel>)> = {
        let workers = lock(&inner.workers);
        workers
            .iter()
            .map(|(id, entry)| {
                (
                    id.clone(),
                    entry.registration_id,
                    Arc::clone(&entry.channel),
                )
            })
            .collect()
    };
    for (worker_id, registration_id, channel) in targets {
        if !inner.running.load(Ordering::SeqCst) {
            break;
        }
        let nonce = inner.next_ping_nonce.fetch_add(1, Ordering::Relaxed);
        if let Err(err) = channel.send(&ServerMessage::Ping { nonce }) {
            remove_worker(
                inner,
                &worker_id,
                registration_id,
                &format!("heartbeat send failed: {err}"),
            );
        }
    }
}

fn handle_connection(inner: Arc<ServerInner>, mut stream: TcpStream, peer: SocketAddr) {
    let Some(_stream_registration) = inner.track_stream(&stream) else {
        return;
    };
    let remote_addr = peer.to_string();
    let _ = stream.set_nodelay(true);

    let psk = lock(&inner.pairing).psk;
    let handshake = protocol::server_handshake(
        &mut stream,
        &inner.config.identity,
        &psk,
        inner.config.handshake_timeout,
    );
    let handshake = match handshake {
        Ok(handshake) => handshake,
        Err(err) => {
            if inner.running.load(Ordering::SeqCst) {
                inner.emit(ServerEvent::PairingRejected {
                    remote_addr,
                    reason: err.to_string(),
                });
            }
            return;
        }
    };
    let channel = match SecureChannel::new(&stream, handshake.transport, inner.config.max_frame_len)
    {
        Ok(channel) => channel,
        Err(err) => {
            if inner.running.load(Ordering::SeqCst) {
                inner.emit(ServerEvent::PairingRejected {
                    remote_addr,
                    reason: err.to_string(),
                });
            }
            return;
        }
    };
    drop(stream);
    let _ = channel.set_write_timeout(Some(inner.config.write_timeout));

    // First encrypted message must be Register, within one absolute deadline.
    let Some(registration_deadline) = Instant::now().checked_add(inner.config.registration_timeout)
    else {
        return;
    };
    let first = match channel.recv_deadline::<ClientMessage>(registration_deadline) {
        Ok(message) => message,
        Err(err) => {
            if inner.running.load(Ordering::SeqCst) {
                let reason = if err.is_timeout() {
                    format!(
                        "timed out waiting for registration after {}",
                        crate::error::format_duration(inner.config.registration_timeout)
                    )
                } else {
                    format!("failed to receive registration: {err}")
                };
                inner.emit(ServerEvent::RegistrationRejected {
                    remote_addr,
                    worker_id: None,
                    reason: truncate_reason(&reason),
                });
            }
            return;
        }
    };
    let registration = match first {
        ClientMessage::Register(registration) => registration,
        _ => {
            reject_registration(
                &inner,
                &channel,
                &remote_addr,
                "registration_rejected",
                None,
                "expected register as the first message",
            );
            return;
        }
    };

    let claimed_id = if !registration.worker_id.is_empty() && registration.worker_id.len() <= 64 {
        Some(registration.worker_id.clone())
    } else {
        None
    };
    if let Err(reason) = registration.validate_reason() {
        reject_registration(
            &inner,
            &channel,
            &remote_addr,
            "registration_rejected",
            claimed_id,
            &reason,
        );
        return;
    }
    let registration = registration.canonicalized();
    let worker_id = registration.worker_id.clone();

    // Serialize registration for this id from duplicate check through insertion
    // and Welcome delivery, so a racing second registration cannot interleave
    // with the first job send.
    let registration_guard = lock(&inner.registration_lock);
    if !inner.running.load(Ordering::SeqCst) {
        return;
    }
    if inner.is_registered(&worker_id) {
        drop(registration_guard);
        reject_registration(
            &inner,
            &channel,
            &remote_addr,
            "worker_id_in_use",
            Some(worker_id),
            "a worker with this id is already connected",
        );
        return;
    }

    let welcome = ServerMessage::Welcome {
        worker_id: worker_id.clone(),
        heartbeat_interval_ms: duration_millis(inner.config.heartbeat_interval),
    };
    if let Err(err) = channel.send(&welcome) {
        drop(registration_guard);
        if inner.running.load(Ordering::SeqCst) {
            inner.emit(ServerEvent::RegistrationRejected {
                remote_addr,
                worker_id: Some(worker_id),
                reason: truncate_reason(&format!("failed to send welcome: {err}")),
            });
        }
        return;
    }

    let now = Instant::now();
    let timestamp = now_ms();
    let snapshot = WorkerSnapshot {
        id: worker_id.clone(),
        name: registration.name,
        roles: registration.roles,
        capabilities: registration.capabilities,
        labels: registration.labels,
        remote_addr: peer.to_string(),
        fingerprint: fingerprint_for_public_key(&handshake.remote_static),
        connected_at_ms: timestamp,
        last_seen_ms: timestamp,
        busy: false,
        current_job: None,
        jobs_succeeded: 0,
        jobs_failed: 0,
        jobs_timed_out: 0,
        jobs_rejected: 0,
    };
    let registration_id = inner
        .next_registration_id
        .fetch_add(1, Ordering::Relaxed);
    let entry = WorkerEntry {
        registration_id,
        snapshot: snapshot.clone(),
        channel: Arc::clone(&channel),
        last_seen_instant: now,
        current_output_bytes: 0,
        output_truncated: false,
    };
    lock(&inner.workers).insert(worker_id.clone(), entry);
    drop(registration_guard);

    inner.emit(ServerEvent::WorkerConnected { worker: snapshot });
    // A bounded read poll lets the handler notice stop/removal promptly on
    // every platform (shutdown does not reliably wake a blocked recv on
    // Windows) without treating an idle connection as broken. Error::Timeout
    // is only produced when no byte of a frame arrived yet; a timeout in the
    // middle of a frame is fatal and handled by the generic error arm.
    let handler_poll_interval = inner
        .config
        .heartbeat_interval
        .min(Duration::from_millis(200))
        .max(Duration::from_millis(20));
    let _ = channel.set_read_timeout(Some(handler_poll_interval));

    let mut reason = String::from("connection closed");
    loop {
        if !inner.running.load(Ordering::SeqCst) {
            reason = "server stopped".to_string();
            break;
        }
        if !inner.is_registration_active(&worker_id, registration_id) {
            // The monitor/reaper removed this worker concurrently; it already
            // emitted the disconnect events.
            reason.clear();
            break;
        }
        match channel.recv::<ClientMessage>() {
            Ok(message) => {
                touch_worker(&inner, &worker_id, registration_id);
                if let Err(err) =
                    handle_client_message(&inner, &worker_id, registration_id, message)
                {
                    reason = truncate_reason(&err);
                    break;
                }
                if !inner.is_registration_active(&worker_id, registration_id) {
                    // The monitor/reaper removed this worker concurrently;
                    // it already emitted the disconnect events.
                    reason.clear();
                    break;
                }
            }
            Err(Error::Timeout) => continue,
            Err(err) => {
                reason = if !inner.running.load(Ordering::SeqCst) {
                    "server stopped".to_string()
                } else {
                    truncate_reason(&format!("connection lost: {err}"))
                };
                break;
            }
        }
    }
    if !reason.is_empty() {
        remove_worker(&inner, &worker_id, registration_id, &reason);
    }
}

fn reject_registration(
    inner: &Arc<ServerInner>,
    channel: &SecureChannel,
    remote_addr: &str,
    code: &str,
    worker_id: Option<String>,
    reason: &str,
) {
    let reason = truncate_reason(reason);
    let _ = channel.send(&ServerMessage::Error {
        code: code.to_string(),
        message: reason.clone(),
    });
    inner.emit(ServerEvent::RegistrationRejected {
        remote_addr: remote_addr.to_string(),
        worker_id,
        reason,
    });
}

fn truncate_reason(reason: &str) -> String {
    reason.chars().take(MAX_REASON_CHARS).collect()
}

fn touch_worker(inner: &ServerInner, worker_id: &str, registration_id: u64) {
    let timestamp = now_ms();
    let mut workers = lock(&inner.workers);
    if let Some(entry) = workers.get_mut(worker_id) {
        if entry.registration_id != registration_id {
            return;
        }
        entry.snapshot.last_seen_ms = timestamp;
        entry.last_seen_instant = Instant::now();
    }
}

fn handle_client_message(
    inner: &Arc<ServerInner>,
    worker_id: &str,
    registration_id: u64,
    message: ClientMessage,
) -> std::result::Result<(), String> {
    let mut workers = lock(&inner.workers);
    let entry = workers
        .get_mut(worker_id)
        .filter(|entry| entry.registration_id == registration_id)
        .ok_or_else(|| "worker is no longer registered".to_string())?;

    match message {
        ClientMessage::Register(_) => {
            Err("unexpected register message after registration".to_string())
        }
        ClientMessage::Pong { .. } => Ok(()),
        ClientMessage::JobAccepted { job_id } => {
            if current_job_id(entry).as_deref() == Some(job_id.as_str()) {
                Ok(())
            } else {
                Err(format!("job_accepted for unknown job `{job_id}`"))
            }
        }
        ClientMessage::JobRejected { job_id, reason } => {
            if current_job_id(entry).as_deref() != Some(job_id.as_str()) {
                return Err(format!("job_rejected for unknown job `{job_id}`"));
            }
            entry.snapshot.current_job = None;
            entry.snapshot.busy = false;
            entry.snapshot.jobs_rejected = entry.snapshot.jobs_rejected.saturating_add(1);
            entry.current_output_bytes = 0;
            entry.output_truncated = false;
            let reason = truncate_reason(&reason);
            inner.emit(ServerEvent::JobRejected {
                job_id,
                worker_id: worker_id.to_string(),
                reason,
            });
            inner.emit(ServerEvent::WorkerUpdated {
                worker: entry.snapshot.clone(),
            });
            Ok(())
        }
        ClientMessage::JobOutput {
            job_id,
            stream,
            data,
        } => {
            if current_job_id(entry).as_deref() != Some(job_id.as_str()) {
                return Err(format!("job_output for unknown job `{job_id}`"));
            }
            if data.is_empty() {
                return Err("empty job_output frame".to_string());
            }
            let cost = data.len().saturating_add(JOB_OUTPUT_FRAME_OVERHEAD);
            let fits = entry
                .current_output_bytes
                .checked_add(cost)
                .map(|total| total <= inner.config.max_job_output_bytes)
                .unwrap_or(false);
            if fits {
                entry.current_output_bytes += cost;
                inner.emit(ServerEvent::JobOutput {
                    job_id,
                    worker_id: worker_id.to_string(),
                    stream,
                    data,
                });
            } else {
                // Drop excess output but keep the job/connection alive; the
                // truncation flag is reported in JobFinished.
                entry.output_truncated = true;
            }
            Ok(())
        }
        ClientMessage::JobFinished(mut result) => {
            if current_job_id(entry).as_deref() != Some(result.job_id.as_str()) {
                return Err(format!("job_finished for unknown job `{}`", result.job_id));
            }
            if entry.output_truncated {
                result.output_truncated = true;
            }
            entry.snapshot.current_job = None;
            entry.snapshot.busy = false;
            entry.current_output_bytes = 0;
            entry.output_truncated = false;
            if result.timed_out {
                entry.snapshot.jobs_timed_out = entry.snapshot.jobs_timed_out.saturating_add(1);
            } else if result.is_success() {
                entry.snapshot.jobs_succeeded = entry.snapshot.jobs_succeeded.saturating_add(1);
            } else {
                entry.snapshot.jobs_failed = entry.snapshot.jobs_failed.saturating_add(1);
            }
            inner.emit(ServerEvent::JobFinished {
                job_id: result.job_id.clone(),
                worker_id: worker_id.to_string(),
                result,
            });
            inner.emit(ServerEvent::WorkerUpdated {
                worker: entry.snapshot.clone(),
            });
            Ok(())
        }
    }
}

fn current_job_id(entry: &WorkerEntry) -> Option<String> {
    entry
        .snapshot
        .current_job
        .as_ref()
        .map(|job| job.job_id.clone())
}

/// Removes a worker exactly once. Returns `true` if this call removed it and
/// emitted the disconnect events.
fn remove_worker(
    inner: &Arc<ServerInner>,
    worker_id: &str,
    registration_id: u64,
    reason: &str,
) -> bool {
    let removed = {
        let mut workers = lock(&inner.workers);
        if workers
            .get(worker_id)
            .is_some_and(|entry| entry.registration_id == registration_id)
        {
            workers.remove(worker_id)
        } else {
            None
        }
    };
    let Some(entry) = removed else {
        return false;
    };
    entry.channel.shutdown();
    let reason = truncate_reason(reason);

    // A job owned by a vanished worker is reported as finished with an error
    // so the UI never keeps a job in "running" state forever.
    if let Some(job) = entry.snapshot.current_job.as_ref() {
        let now = now_ms();
        let result = JobResult {
            job_id: job.job_id.clone(),
            exit_code: None,
            duration_ms: now.saturating_sub(job.started_at_ms),
            timed_out: false,
            output_truncated: entry.output_truncated,
            error: Some(format!("worker disconnected: {reason}")),
        };
        inner.emit(ServerEvent::JobFinished {
            job_id: job.job_id.clone(),
            worker_id: worker_id.to_string(),
            result,
        });
    }
    inner.emit(ServerEvent::WorkerDisconnected {
        worker_id: worker_id.to_string(),
        name: entry.snapshot.name.clone(),
        reason,
    });
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::crypto::pairing_psk;
    use crate::protocol::{client_handshake, ClientMessage, ServerMessage};
    use crate::types::{CurrentJob, OutputStream, WorkerRegistration, WorkerRole};
    use std::sync::atomic::AtomicUsize;
    use std::sync::mpsc::RecvTimeoutError;

    fn register_fake_worker(
        server: &Server,
        worker_id: &str,
        roles: Vec<WorkerRole>,
    ) -> Arc<SecureChannel> {
        let psk = pairing_psk(&server.pairing_code()).unwrap();
        let identity = ServerIdentity::generate().unwrap();
        let mut stream = TcpStream::connect(server.local_addr()).unwrap();
        stream.set_nodelay(true).unwrap();
        let hs = client_handshake(
            &mut stream,
            &identity,
            &psk,
            None,
            Duration::from_secs(2),
        )
        .unwrap();
        let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap();
        channel
            .set_read_timeout(Some(Duration::from_secs(2)))
            .unwrap();
        channel
            .send(&ClientMessage::Register(WorkerRegistration {
                worker_id: worker_id.to_string(),
                name: "Fake Worker".to_string(),
                roles,
                capabilities: Vec::new(),
                labels: Default::default(),
            }))
            .unwrap();
        match channel.recv::<ServerMessage>().unwrap() {
            ServerMessage::Welcome {
                worker_id: welcomed,
                ..
            } => assert_eq!(welcomed, worker_id),
            other => panic!("expected Welcome, got {other:?}"),
        }
        drop(stream);
        let deadline = Instant::now() + Duration::from_secs(2);
        while Instant::now() < deadline && server.worker(worker_id).is_none() {
            thread::sleep(Duration::from_millis(5));
        }
        assert!(server.worker(worker_id).is_some(), "worker did not register");
        channel
    }

    #[test]
    fn stale_registration_id_cannot_remove_or_mutate_new_worker_with_same_id() {
        let identity = ServerIdentity::generate().unwrap();
        let config = ServerConfig::new("127.0.0.1:0".parse().unwrap(), identity);
        let (server, _rx) = Server::start(config).unwrap();
        let _client = register_fake_worker(&server, "reused-id", vec![WorkerRole::Compile]);
        let inner = Arc::clone(&server.inner);
        let old_registration_id = {
            let workers = lock(&inner.workers);
            workers.get("reused-id").unwrap().registration_id
        };
        let new_registration_id = old_registration_id.wrapping_add(1);
        {
            // Simulate the old worker being reaped and a new connection with
            // the same reusable id already registered.
            let mut workers = lock(&inner.workers);
            let old = workers.get("reused-id").unwrap();
            let replacement = WorkerEntry {
                registration_id: new_registration_id,
                snapshot: old.snapshot.clone(),
                channel: Arc::clone(&old.channel),
                last_seen_instant: old.last_seen_instant,
                current_output_bytes: 0,
                output_truncated: false,
            };
            workers.insert("reused-id".to_string(), replacement);
        }
        assert!(!remove_worker(
            &inner,
            "reused-id",
            old_registration_id,
            "stale cleanup"
        ));
        assert!(inner.is_registration_active("reused-id", new_registration_id));
        assert_eq!(server.workers().len(), 1);

        let before = lock(&inner.workers)["reused-id"].snapshot.last_seen_ms;
        thread::sleep(Duration::from_millis(2));
        touch_worker(&inner, "reused-id", old_registration_id);
        assert_eq!(
            lock(&inner.workers)["reused-id"].snapshot.last_seen_ms,
            before
        );
        assert!(handle_client_message(
            &inner,
            "reused-id",
            old_registration_id,
            ClientMessage::Pong { nonce: 1 },
        )
        .is_err());
        assert!(remove_worker(
            &inner,
            "reused-id",
            new_registration_id,
            "real disconnect"
        ));
        assert!(server.worker("reused-id").is_none());
        server.stop();
    }

    #[test]
    fn empty_job_output_is_rejected_and_frames_charge_budget() {
        let identity = ServerIdentity::generate().unwrap();
        let mut config = ServerConfig::new("127.0.0.1:0".parse().unwrap(), identity);
        config.max_job_output_bytes = 200;
        let (server, _rx) = Server::start(config).unwrap();
        let _client = register_fake_worker(&server, "budget-id", vec![WorkerRole::Compile]);
        let inner = Arc::clone(&server.inner);
        let registration_id = {
            let mut workers = lock(&inner.workers);
            let entry = workers.get_mut("budget-id").unwrap();
            entry.snapshot.busy = true;
            entry.snapshot.current_job = Some(CurrentJob {
                job_id: "job-1".to_string(),
                role: WorkerRole::Compile,
                program: "true".to_string(),
                started_at_ms: now_ms(),
            });
            entry.registration_id
        };
        assert!(handle_client_message(
            &inner,
            "budget-id",
            registration_id,
            ClientMessage::JobOutput {
                job_id: "job-1".to_string(),
                stream: OutputStream::Stdout,
                data: String::new(),
            },
        )
        .is_err());
        let payload = "x".repeat(100);
        assert!(handle_client_message(
            &inner,
            "budget-id",
            registration_id,
            ClientMessage::JobOutput {
                job_id: "job-1".to_string(),
                stream: OutputStream::Stdout,
                data: payload.clone(),
            },
        )
        .is_ok());
        let after_first = lock(&inner.workers)["budget-id"].current_output_bytes;
        assert_eq!(after_first, 100 + JOB_OUTPUT_FRAME_OVERHEAD);
        assert!(handle_client_message(
            &inner,
            "budget-id",
            registration_id,
            ClientMessage::JobOutput {
                job_id: "job-1".to_string(),
                stream: OutputStream::Stdout,
                data: payload,
            },
        )
        .is_ok());
        let (bytes, truncated) = {
            let workers = lock(&inner.workers);
            let entry = &workers["budget-id"];
            (entry.current_output_bytes, entry.output_truncated)
        };
        assert_eq!(bytes, after_first);
        assert!(truncated);
        server.stop();
    }

    #[test]
    fn unresponsive_worker_is_pinged_and_reaped_after_worker_timeout() {
        let identity = ServerIdentity::generate().unwrap();
        let mut config = ServerConfig::new("127.0.0.1:0".parse().unwrap(), identity);
        config.heartbeat_interval = Duration::from_millis(40);
        config.worker_timeout = Duration::from_millis(250);
        config.handshake_timeout = Duration::from_secs(1);
        config.registration_timeout = Duration::from_secs(1);
        config.write_timeout = Duration::from_secs(1);
        let (server, rx) = Server::start(config).unwrap();
        let addr = server.local_addr();
        let psk = pairing_psk(&server.pairing_code()).unwrap();
        let fake_identity = ServerIdentity::generate().unwrap();
        let ping_count = Arc::new(AtomicUsize::new(0));
        let pings = Arc::clone(&ping_count);

        let fake_worker = thread::spawn(move || {
            let mut stream = TcpStream::connect(addr).unwrap();
            stream.set_nodelay(true).unwrap();
            let hs = client_handshake(
                &mut stream,
                &fake_identity,
                &psk,
                None,
                Duration::from_secs(2),
            )
            .unwrap();
            let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap();
            let _ = channel.set_read_timeout(Some(Duration::from_secs(5)));
            channel
                .send(&ClientMessage::Register(WorkerRegistration {
                    worker_id: "lazy-worker".to_string(),
                    name: "Lazy Worker".to_string(),
                    roles: vec![WorkerRole::Compile],
                    capabilities: Vec::new(),
                    labels: Default::default(),
                }))
                .unwrap();
            match channel.recv::<ServerMessage>().unwrap() {
                ServerMessage::Welcome { worker_id, .. } => assert_eq!(worker_id, "lazy-worker"),
                other => panic!("expected Welcome, got {other:?}"),
            }
            // Deliberately never answer pings; read frames until the controller
            // shuts the connection down after reaping us.
            loop {
                match channel.recv::<ServerMessage>() {
                    Ok(ServerMessage::Ping { .. }) => {
                        pings.fetch_add(1, Ordering::SeqCst);
                    }
                    Ok(_) => {}
                    Err(_) => break,
                }
            }
        });

        let deadline = Instant::now() + Duration::from_secs(4);
        let mut connected = false;
        let mut disconnected_reason = None;
        while Instant::now() < deadline {
            let remaining = deadline.saturating_duration_since(Instant::now());
            match rx.recv_timeout(remaining.min(Duration::from_millis(100))) {
                Ok(ServerEvent::WorkerConnected { worker }) => {
                    assert_eq!(worker.id, "lazy-worker");
                    connected = true;
                }
                Ok(ServerEvent::WorkerDisconnected {
                    worker_id, reason, ..
                }) if worker_id == "lazy-worker" => {
                    disconnected_reason = Some(reason);
                    break;
                }
                Ok(_) => {}
                Err(RecvTimeoutError::Timeout) => continue,
                Err(RecvTimeoutError::Disconnected) => break,
            }
        }
        assert!(connected, "worker never registered");
        let reason = disconnected_reason.expect("unresponsive worker was not reaped");
        assert!(reason.contains("heartbeat timed out"), "reason: {reason}");
        assert!(
            ping_count.load(Ordering::SeqCst) >= 1,
            "controller did not send pings before reaping"
        );
        assert!(server.worker("lazy-worker").is_none());
        fake_worker.join().unwrap();
        server.stop();
    }
}
