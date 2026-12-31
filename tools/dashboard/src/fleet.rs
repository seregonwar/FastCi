//! State for the private-LAN worker fleet and the secure controller server.
//!
//! The actual encrypted transport lives in the `worker-net` crate. This module
//! turns its snapshots and event stream into UI-friendly state and provides
//! small pure helpers (argument tokenizing, log caps, local endpoint
//! discovery) that can be tested without a GUI.

use std::collections::HashMap;
use std::net::{IpAddr, SocketAddr, UdpSocket};
use std::sync::mpsc::Receiver;
use std::time::{SystemTime, UNIX_EPOCH};

use worker_net::{
    JobResult, JobSpec, OutputStream, Server, ServerConfig, ServerEvent, ServerIdentity,
    WorkerRole, WorkerSnapshot,
};

/// Keep at most this many bytes of a job log in the UI.
pub const MAX_JOB_LOG_BYTES: usize = 128 * 1024;
/// Number of recent activity messages kept for the fleet panel.
const MAX_ACTIVITY: usize = 30;
/// Default worker server port on the private network.
pub const DEFAULT_FLEET_PORT: u16 = 8788;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum JobState {
    Running,
    Succeeded,
    Failed,
    TimedOut,
    Rejected,
}

#[derive(Debug, Clone, PartialEq)]
pub struct FleetJob {
    pub id: String,
    pub worker_id: String,
    pub role: WorkerRole,
    pub program: String,
    pub args: Vec<String>,
    /// Unix milliseconds when the controller dispatched the job.
    pub started_ms: u64,
    pub state: JobState,
    pub result: Option<JobResult>,
    pub error: Option<String>,
    pub log: String,
    pub output_truncated: bool,
}

impl FleetJob {
    pub fn command_line(&self) -> String {
        if self.args.is_empty() {
            self.program.clone()
        } else {
            format!("{} {}", self.program, self.args.join(" "))
        }
    }
}

fn now_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|duration| duration.as_millis().min(u64::MAX as u128) as u64)
        .unwrap_or(0)
}

/// Returns the machine's preferred non-loopback IPv4 address, if one can be
/// discovered without sending traffic. Opening a UDP socket and connecting it
/// only asks the OS for the route it would use.
pub fn local_lan_ip() -> Option<IpAddr> {
    let socket = UdpSocket::bind("0.0.0.0:0").ok()?;
    socket.connect("10.255.255.255:9").ok()?;
    let ip = socket.local_addr().ok()?.ip();
    if ip.is_loopback() || ip.is_unspecified() {
        None
    } else {
        Some(ip)
    }
}

/// Human endpoint for workers: LAN IP when available, otherwise loopback.
pub fn suggested_endpoint(port: u16) -> String {
    match local_lan_ip() {
        Some(ip) => format!("{ip}:{port}"),
        None => format!("127.0.0.1:{port}"),
    }
}

/// Splits a single-line argument string into arguments without invoking a
/// shell. Supports single quotes, double quotes and backslash escapes inside
/// double quotes or before whitespace/quotes. Returns an error on an
/// unterminated quote or a trailing escape.
pub fn parse_args(input: &str) -> Result<Vec<String>, String> {
    let mut args = Vec::new();
    let mut current = String::new();
    let mut has_token = false;
    let mut in_single = false;
    let mut in_double = false;
    let mut chars = input.chars().peekable();
    while let Some(ch) = chars.next() {
        if in_single {
            if ch == '\'' {
                in_single = false;
            } else {
                current.push(ch);
            }
            continue;
        }
        if in_double {
            match ch {
                '"' => in_double = false,
                '\\' => match chars.next() {
                    Some(next @ ('"' | '\\')) => current.push(next),
                    Some(other) => {
                        current.push('\\');
                        current.push(other);
                    }
                    None => return Err("trailing backslash in arguments".to_owned()),
                },
                other => current.push(other),
            }
            continue;
        }
        match ch {
            '\'' => {
                in_single = true;
                has_token = true;
            }
            '"' => {
                in_double = true;
                has_token = true;
            }
            '\\' => match chars.peek().copied() {
                Some(next)
                    if next.is_whitespace() || next == '"' || next == '\'' || next == '\\' =>
                {
                    chars.next();
                    current.push(next);
                    has_token = true;
                }
                Some(_) => {
                    current.push('\\');
                    has_token = true;
                }
                None => return Err("trailing backslash in arguments".to_owned()),
            },
            c if c.is_whitespace() => {
                if has_token {
                    args.push(std::mem::take(&mut current));
                    has_token = false;
                }
            }
            other => {
                current.push(other);
                has_token = true;
            }
        }
    }
    if in_single || in_double {
        return Err("unterminated quote in arguments".to_owned());
    }
    if has_token {
        args.push(current);
    }
    Ok(args)
}

fn append_log(job: &mut FleetJob, data: &str) {
    if data.is_empty() {
        return;
    }
    job.log.push_str(data);
    if job.log.len() > MAX_JOB_LOG_BYTES {
        let mut start = job.log.len() - MAX_JOB_LOG_BYTES;
        while start < job.log.len() && !job.log.is_char_boundary(start) {
            start += 1;
        }
        *job = FleetJob {
            log: job.log[start..].to_owned(),
            output_truncated: true,
            ..job.clone()
        };
    }
}

/// State of the worker server, connected fleet, dispatch form and job history.
pub struct FleetState {
    pub server: Option<Server>,
    pub events: Option<Receiver<ServerEvent>>,
    /// Incremented whenever the server is started or stopped; asynchronous
    /// event pumps check it to stop when a server is replaced.
    pub generation: u64,
    pub workers: Vec<WorkerSnapshot>,
    pub jobs: Vec<FleetJob>,
    pub selected_job: Option<String>,
    pub selected_worker: Option<String>,
    pub dispatch_role: WorkerRole,
    pub dispatch_target: Option<String>,
    pub dispatch_program: String,
    pub dispatch_args: String,
    pub dispatch_timeout_secs: String,
    pub dispatch_error: Option<String>,
    pub server_error: Option<String>,
    pub notice: Option<String>,
    pub activity: Vec<String>,
    pending_args: HashMap<String, Vec<String>>,
    pending_workers: HashMap<String, String>,
}

impl Default for FleetState {
    fn default() -> Self {
        Self::new()
    }
}

impl FleetState {
    pub fn new() -> Self {
        Self {
            server: None,
            events: None,
            generation: 0,
            workers: Vec::new(),
            jobs: Vec::new(),
            selected_job: None,
            selected_worker: None,
            dispatch_role: WorkerRole::Compile,
            dispatch_target: None,
            dispatch_program: String::new(),
            dispatch_args: String::new(),
            dispatch_timeout_secs: "60".to_owned(),
            dispatch_error: None,
            server_error: None,
            notice: None,
            activity: Vec::new(),
            pending_args: HashMap::new(),
            pending_workers: HashMap::new(),
        }
    }

    pub fn is_running(&self) -> bool {
        self.server
            .as_ref()
            .map(|s| s.is_running())
            .unwrap_or(false)
    }

    pub fn local_addr(&self) -> Option<SocketAddr> {
        self.server.as_ref().map(|server| server.local_addr())
    }

    pub fn pairing_code(&self) -> Option<String> {
        self.server.as_ref().map(|server| server.pairing_code())
    }

    pub fn fingerprint(&self) -> Option<String> {
        self.server.as_ref().map(|server| server.fingerprint())
    }

    pub fn start_server(
        &mut self,
        bind: SocketAddr,
        identity: ServerIdentity,
    ) -> Result<SocketAddr, String> {
        self.stop_server();
        self.server_error = None;
        let config = ServerConfig::new(bind, identity);
        match Server::start(config) {
            Ok((server, receiver)) => {
                let address = server.local_addr();
                self.server = Some(server);
                self.events = Some(receiver);
                self.generation = self.generation.wrapping_add(1);
                self.workers.clear();
                self.notice = Some(format!(
                    "Worker server listening on {}",
                    display_endpoint(address, None)
                ));
                self.activity.clear();
                self.push_activity(format!(
                    "Secure worker server started on {address}; Noise XXpsk3 (X25519, ChaCha20-Poly1305, BLAKE2s)"
                ));
                Ok(address)
            }
            Err(error) => {
                let message = format!("Could not start the worker server on {bind}: {error}");
                self.server_error = Some(message.clone());
                Err(message)
            }
        }
    }

    pub fn stop_server(&mut self) {
        if let Some(server) = self.server.take() {
            server.stop();
            self.generation = self.generation.wrapping_add(1);
            self.workers.clear();
            self.selected_worker = None;
            self.events = None;
            self.notice = Some("Worker server stopped".to_owned());
            self.push_activity("Worker server stopped".to_owned());
            for job in &mut self.jobs {
                if job.state == JobState::Running {
                    job.state = JobState::Failed;
                    job.error = Some("Worker server stopped".to_owned());
                }
            }
        }
    }

    pub fn rotate_pairing_code(&mut self) -> Result<String, String> {
        let Some(server) = self.server.as_ref() else {
            return Err("Worker server is not running.".to_owned());
        };
        match server.rotate_pairing_code() {
            Ok(code) => {
                self.notice = Some("Pairing code rotated. Old code no longer works.".to_owned());
                Ok(code)
            }
            Err(error) => {
                let message = format!("Could not rotate the pairing code: {error}");
                self.server_error = Some(message.clone());
                Err(message)
            }
        }
    }

    fn push_activity(&mut self, message: String) {
        self.activity.push(message);
        if self.activity.len() > MAX_ACTIVITY {
            let overflow = self.activity.len() - MAX_ACTIVITY;
            self.activity.drain(0..overflow);
        }
    }

    /// Drains server events and refreshes worker snapshots. Returns `true`
    /// when anything visible changed.
    pub fn drain_events(&mut self) -> bool {
        let mut changed = false;
        loop {
            let event = match self
                .events
                .as_ref()
                .and_then(|events| events.try_recv().ok())
            {
                Some(event) => event,
                None => break,
            };
            changed = true;
            self.apply_event(event);
        }
        if let Some(server) = &self.server {
            let latest = server.workers();
            if latest != self.workers {
                self.workers = latest;
                changed = true;
            }
        }
        changed
    }

    fn worker_name(&self, worker_id: &str) -> Option<String> {
        self.workers
            .iter()
            .find(|worker| worker.id == worker_id)
            .map(|worker| worker.name.clone())
    }

    fn apply_event(&mut self, event: ServerEvent) {
        match event {
            ServerEvent::WorkerConnected { worker } => {
                self.push_activity(format!(
                    "Worker {} joined as {}",
                    worker.name,
                    role_list(&worker.roles)
                ));
                self.notice = Some(format!(
                    "{} joined as {}",
                    worker.name,
                    role_list(&worker.roles)
                ));
                if self.selected_worker.is_none() {
                    self.selected_worker = Some(worker.id.clone());
                }
                self.workers = self
                    .server
                    .as_ref()
                    .map(|server| server.workers())
                    .unwrap_or_else(|| vec![worker]);
            }
            ServerEvent::WorkerUpdated { worker } => {
                self.workers = self
                    .server
                    .as_ref()
                    .map(|server| server.workers())
                    .unwrap_or_else(|| vec![worker]);
            }
            ServerEvent::WorkerDisconnected {
                worker_id,
                name,
                reason,
            } => {
                self.push_activity(format!("Worker {name} disconnected: {reason}"));
                self.notice = Some(format!("Worker {name} disconnected"));
                if self.selected_worker.as_deref() == Some(worker_id.as_str()) {
                    self.selected_worker = None;
                }
                if self.dispatch_target.as_deref() == Some(worker_id.as_str()) {
                    self.dispatch_target = None;
                }
                for job in &mut self.jobs {
                    if job.state == JobState::Running && job.worker_id == worker_id {
                        job.state = JobState::Failed;
                        job.error = Some(format!("Worker disconnected: {reason}"));
                    }
                }
            }
            ServerEvent::PairingRejected {
                remote_addr,
                reason,
            } => {
                self.notice = Some(format!("Pairing rejected from {remote_addr}: {reason}"));
                self.push_activity(format!("Pairing rejected from {remote_addr}: {reason}"));
            }
            ServerEvent::RegistrationRejected {
                remote_addr,
                worker_id,
                reason,
            } => {
                let who = worker_id.unwrap_or_else(|| remote_addr.clone());
                self.notice = Some(format!("Worker registration rejected ({who}): {reason}"));
                self.push_activity(format!(
                    "Registration rejected from {remote_addr}: {reason}"
                ));
            }
            ServerEvent::PairingCodeRotated { .. } => {
                self.push_activity(
                    "Pairing code rotated; existing workers stay connected".to_owned(),
                );
            }
            ServerEvent::JobStarted {
                job_id,
                worker_id,
                role,
                program,
            } => {
                let args = self.pending_args.remove(&job_id).unwrap_or_default();
                let worker_name = self
                    .worker_name(&worker_id)
                    .or_else(|| self.pending_workers.remove(&job_id))
                    .unwrap_or_else(|| worker_id.clone());
                let job = FleetJob {
                    id: job_id.clone(),
                    worker_id: worker_id.clone(),
                    role,
                    program: program.clone(),
                    args,
                    started_ms: now_ms(),
                    state: JobState::Running,
                    result: None,
                    error: None,
                    log: String::new(),
                    output_truncated: false,
                };
                if let Some(existing) = self.jobs.iter_mut().find(|job| job.id == job_id) {
                    *existing = job;
                } else {
                    self.jobs.push(job);
                }
                self.push_activity(format!(
                    "Job {job_id} started on {worker_name}: {program} ({role})"
                ));
                if self.selected_job.is_none() {
                    self.selected_job = Some(job_id);
                }
            }
            ServerEvent::JobOutput {
                job_id,
                worker_id,
                stream,
                data,
            } => {
                if let Some(job) = self.jobs.iter_mut().find(|job| job.id == job_id) {
                    append_log(job, &data);
                } else {
                    let mut job = FleetJob {
                        id: job_id.clone(),
                        worker_id: worker_id.clone(),
                        role: self.dispatch_role,
                        program: String::new(),
                        args: Vec::new(),
                        started_ms: now_ms(),
                        state: JobState::Running,
                        result: None,
                        error: None,
                        log: String::new(),
                        output_truncated: false,
                    };
                    append_log(&mut job, &data);
                    let _ = stream;
                    self.jobs.push(job);
                }
            }
            ServerEvent::JobFinished {
                job_id,
                worker_id,
                result,
            } => {
                let state = if result.is_success() {
                    JobState::Succeeded
                } else if result.timed_out {
                    JobState::TimedOut
                } else {
                    JobState::Failed
                };
                let worker_name = self
                    .worker_name(&worker_id)
                    .unwrap_or_else(|| worker_id.clone());
                if let Some(job) = self.jobs.iter_mut().find(|job| job.id == job_id) {
                    job.state = state;
                    job.output_truncated |= result.output_truncated;
                    job.error = result.error.clone();
                    job.result = Some(result.clone());
                } else {
                    self.jobs.push(FleetJob {
                        id: job_id.clone(),
                        worker_id: worker_id.clone(),
                        role: self.dispatch_role,
                        program: String::new(),
                        args: Vec::new(),
                        started_ms: now_ms(),
                        state,
                        error: result.error.clone(),
                        result: Some(result.clone()),
                        log: String::new(),
                        output_truncated: result.output_truncated,
                    });
                }
                let summary = match state {
                    JobState::Succeeded => "succeeded".to_owned(),
                    JobState::TimedOut => "timed out".to_owned(),
                    JobState::Failed => format!(
                        "failed{}",
                        result
                            .exit_code
                            .map(|code| format!(" (exit {code})"))
                            .unwrap_or_default()
                    ),
                    _ => "finished".to_owned(),
                };
                self.push_activity(format!("Job {job_id} on {worker_name} {summary}"));
                self.notice = Some(format!("Job {job_id} {summary}"));
                self.pending_workers.remove(&job_id);
            }
            ServerEvent::JobRejected {
                job_id,
                worker_id,
                reason,
            } => {
                if let Some(job) = self.jobs.iter_mut().find(|job| job.id == job_id) {
                    job.state = JobState::Rejected;
                    job.error = Some(reason.clone());
                }
                let worker_name = self
                    .worker_name(&worker_id)
                    .unwrap_or_else(|| worker_id.clone());
                self.push_activity(format!(
                    "Job {job_id} was refused by {worker_name}: {reason}"
                ));
                self.notice = Some(format!("Job {job_id} refused: {reason}"));
            }
        }
    }

    /// Dispatches a validated job to `target` or to the best idle worker.
    pub fn dispatch(&mut self, spec: JobSpec, target: Option<&str>) -> Result<String, String> {
        let Some(server) = self.server.as_ref() else {
            return Err("Worker server is not running.".to_owned());
        };
        if !server.is_running() {
            return Err("Worker server is not running.".to_owned());
        }
        let result = match target {
            Some(worker_id) => server.dispatch_job(worker_id, spec.clone()),
            None => server.dispatch_to_idle(spec.clone()),
        };
        match result {
            Ok(job_id) => {
                self.dispatch_error = None;
                self.pending_args.insert(job_id.clone(), spec.args.clone());
                if let Some(worker_id) = target {
                    if let Some(name) = self.worker_name(worker_id) {
                        self.pending_workers.insert(job_id.clone(), name);
                    }
                }
                self.selected_job = Some(job_id.clone());
                self.notice = Some(format!("Job {job_id} queued for {} workers", spec.role));
                Ok(job_id)
            }
            Err(error) => {
                let message = error.to_string();
                self.dispatch_error = Some(message.clone());
                Err(message)
            }
        }
    }

    /// Parses the dispatch form into a [`JobSpec`]. Returns a user-facing error.
    pub fn draft_spec(&self) -> Result<JobSpec, String> {
        let program = self.dispatch_program.trim();
        if program.is_empty() {
            return Err("Enter the program to run on the worker.".to_owned());
        }
        let args = parse_args(&self.dispatch_args)?;
        let timeout_secs: u64 = self
            .dispatch_timeout_secs
            .trim()
            .parse()
            .map_err(|_| "Timeout must be a whole number of seconds.".to_owned())?;
        if timeout_secs == 0 || timeout_secs > 86_400 {
            return Err("Timeout must be between 1 and 86400 seconds.".to_owned());
        }
        let spec = JobSpec::new(self.dispatch_role, program.to_owned())
            .args(args)
            .timeout_ms(timeout_secs * 1000);
        spec.validate().map_err(|error| error.to_string())?;
        Ok(spec)
    }

    /// True while any job is running (used to drive the 1 s UI ticker).
    pub fn has_running_job(&self) -> bool {
        self.jobs.iter().any(|job| job.state == JobState::Running)
    }

    pub fn workers_with_role(&self, role: WorkerRole) -> usize {
        self.workers
            .iter()
            .filter(|worker| worker.roles.contains(&role))
            .count()
    }

    pub fn idle_workers_with_role(&self, role: WorkerRole) -> usize {
        self.workers
            .iter()
            .filter(|worker| !worker.busy && worker.roles.contains(&role))
            .count()
    }
}

pub fn role_list(roles: &[WorkerRole]) -> String {
    roles
        .iter()
        .map(|role| role_label(*role))
        .collect::<Vec<_>>()
        .join(" + ")
}

pub fn role_label(role: WorkerRole) -> &'static str {
    match role {
        WorkerRole::Compile => "Compile",
        WorkerRole::Publish => "Publish",
    }
}

/// Formats an endpoint for display; an unspecified bind address is shown with
/// the suggested LAN address or loopback so the user can copy a usable one.
pub fn display_endpoint(bind: SocketAddr, lan_ip: Option<IpAddr>) -> String {
    let port = bind.port();
    if bind.ip().is_unspecified() {
        match lan_ip.or_else(local_lan_ip) {
            Some(ip) => format!("{ip}:{port}"),
            None => format!("127.0.0.1:{port}"),
        }
    } else {
        bind.to_string()
    }
}

pub fn output_stream_label(stream: OutputStream) -> &'static str {
    match stream {
        OutputStream::Stdout => "stdout",
        OutputStream::Stderr => "stderr",
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::{Duration, Instant};
    use worker_net::{ServerIdentity, WorkerConfig, WorkerHandle};

    #[test]
    fn arg_parser_handles_quotes_and_escapes() {
        assert_eq!(parse_args("").unwrap(), Vec::<String>::new());
        assert_eq!(
            parse_args("build --release -j 4").unwrap(),
            vec!["build", "--release", "-j", "4"]
        );
        assert_eq!(
            parse_args("--message \"hello world\" --name 'a b'").unwrap(),
            vec!["--message", "hello world", "--name", "a b"]
        );
        assert_eq!(
            parse_args(r#"C:\work\file "a \"quoted\" value""#).unwrap(),
            vec![r"C:\work\file", "a \"quoted\" value"]
        );
        assert_eq!(
            parse_args("--empty \"\" x").unwrap(),
            vec!["--empty", "", "x"]
        );
        assert!(parse_args("\"unterminated").is_err());
        assert!(parse_args("'unterminated").is_err());
        assert!(parse_args("trailing\\").is_err());
    }

    #[test]
    fn log_is_capped_on_char_boundary() {
        let mut job = FleetJob {
            id: "job-1".into(),
            worker_id: "w".into(),
            role: WorkerRole::Compile,
            program: "echo".into(),
            args: vec![],
            started_ms: 0,
            state: JobState::Running,
            result: None,
            error: None,
            log: String::new(),
            output_truncated: false,
        };
        append_log(&mut job, "héllo ");
        append_log(&mut job, &"x".repeat(MAX_JOB_LOG_BYTES));
        assert!(job.output_truncated);
        assert!(job.log.len() <= MAX_JOB_LOG_BYTES);
        assert!(job.log.is_char_boundary(0));
    }

    #[test]
    fn draft_spec_validates_fields() {
        let mut state = FleetState::new();
        assert!(state.draft_spec().is_err());
        state.dispatch_program = "cargo".into();
        state.dispatch_args = "build --release".into();
        state.dispatch_timeout_secs = "30".into();
        let spec = state.draft_spec().unwrap();
        assert_eq!(spec.role, WorkerRole::Compile);
        assert_eq!(spec.program, "cargo");
        assert_eq!(spec.args, vec!["build", "--release"]);
        assert_eq!(spec.timeout_ms, 30_000);
        state.dispatch_timeout_secs = "0".into();
        assert!(state.draft_spec().is_err());
        state.dispatch_timeout_secs = "abc".into();
        assert!(state.draft_spec().is_err());
        state.dispatch_timeout_secs = "30".into();
        state.dispatch_args = "\"bad".into();
        assert!(state.draft_spec().is_err());
    }

    #[test]
    fn server_lifecycle_and_pairing_code_rotation() {
        let mut state = FleetState::new();
        assert!(!state.is_running());
        assert!(state
            .dispatch(JobSpec::new(WorkerRole::Compile, "echo"), None)
            .is_err());
        let identity = ServerIdentity::generate().unwrap();
        let addr = state
            .start_server("127.0.0.1:0".parse().unwrap(), identity)
            .unwrap();
        assert!(addr.port() > 0);
        assert!(state.is_running());
        let code = state.pairing_code().unwrap();
        assert!(worker_net::is_valid_pairing_code(&code));
        assert!(state.fingerprint().is_some());
        let rotated = state.rotate_pairing_code().unwrap();
        assert_ne!(code, rotated);
        assert!(state.drain_events()); // PairingCodeRotated event
        assert!(state.activity.iter().any(|line| line.contains("rotated")));
        let generation = state.generation;
        state.stop_server();
        assert!(!state.is_running());
        assert!(state.generation > generation);
        assert!(
            state.drain_events() == false || state.activity.iter().any(|l| l.contains("stopped"))
        );
        assert!(state.stop_server_again_is_safe());
    }

    impl FleetState {
        fn stop_server_again_is_safe(&mut self) -> bool {
            self.stop_server();
            self.server.is_none()
        }
    }

    fn wait_for<F: Fn(&FleetState) -> bool>(
        state: &mut FleetState,
        timeout: Duration,
        check: F,
    ) -> bool {
        let deadline = Instant::now() + timeout;
        loop {
            state.drain_events();
            if check(state) {
                return true;
            }
            if Instant::now() >= deadline {
                return false;
            }
            std::thread::sleep(Duration::from_millis(20));
        }
    }

    #[cfg(windows)]
    fn echo_command(text: &str) -> (&'static str, Vec<String>) {
        ("cmd".into(), vec!["/C".into(), format!("echo {text}")])
    }

    #[cfg(not(windows))]
    fn echo_command(text: &str) -> (&'static str, Vec<String>) {
        ("sh".into(), vec!["-c".into(), format!("echo {text}")])
    }

    #[test]
    fn worker_pairing_role_enforcement_and_job_streaming() {
        let mut state = FleetState::new();
        let identity = ServerIdentity::generate().unwrap();
        let addr = state
            .start_server("127.0.0.1:0".parse().unwrap(), identity)
            .unwrap();
        let code = state.pairing_code().unwrap();
        let work_dir = std::env::temp_dir().join(format!("fastci-fleet-test-{}", now_ms()));
        let worker_config = WorkerConfig::new(
            addr,
            code,
            "test-worker",
            vec![WorkerRole::Compile],
            &work_dir,
        )
        .unwrap();
        let mut worker = WorkerHandle::spawn(worker_config).unwrap();

        assert!(wait_for(&mut state, Duration::from_secs(5), |s| {
            s.workers.len() == 1 && s.workers[0].name == "test-worker"
        }));
        assert_eq!(state.workers[0].roles, vec![WorkerRole::Compile]);
        assert_eq!(state.workers_with_role(WorkerRole::Compile), 1);
        assert_eq!(state.workers_with_role(WorkerRole::Publish), 0);

        // Publish role is refused because the worker only advertises Compile.
        let publish_spec = JobSpec::new(WorkerRole::Publish, "echo");
        assert!(state.dispatch(publish_spec.clone(), None).is_err());
        assert!(state.dispatch_error.as_deref().unwrap().contains("publish"));

        // Compile job runs, streams output and finishes successfully.
        let (program, args) = echo_command("hello-fleet");
        let spec = JobSpec::new(WorkerRole::Compile, program)
            .args(args)
            .timeout_ms(10_000);
        let job_id = state.dispatch(spec, None).unwrap();
        assert!(wait_for(&mut state, Duration::from_secs(10), |s| {
            s.jobs
                .iter()
                .any(|job| job.id == job_id && job.state == JobState::Succeeded)
        }));
        let job = state.jobs.iter().find(|j| j.id == job_id).unwrap();
        assert_eq!(job.role, WorkerRole::Compile);
        assert_eq!(job.worker_id, state.workers[0].id);
        assert!(job.log.contains("hello-fleet"), "log was {:?}", job.log);
        assert!(job.result.as_ref().unwrap().is_success());
        assert_eq!(job.args.len(), 2);
        assert!(!state.has_running_job());

        // Target a busy/unknown worker error is reported, not panicking.
        assert!(state
            .dispatch(JobSpec::new(WorkerRole::Compile, "echo"), Some("missing"))
            .is_err());

        worker.stop().unwrap();
        drop(worker);
        let _ = std::fs::remove_dir_all(work_dir);
        let _ = state.drain_events();
        // Stop server quickly; do not leave background threads around.
        state.stop_server();
    }

    #[test]
    fn wrong_pairing_code_is_reported_as_activity() {
        let mut state = FleetState::new();
        let identity = ServerIdentity::generate().unwrap();
        let addr = state
            .start_server("127.0.0.1:0".parse().unwrap(), identity)
            .unwrap();
        let work_dir = std::env::temp_dir().join(format!("fastci-fleet-bad-{}", now_ms()));
        let wrong_code = "0000-0000-0000-0000-0000-0000-00";
        let config = WorkerConfig::new(
            addr,
            wrong_code,
            "intruder",
            vec![WorkerRole::Compile],
            &work_dir,
        );
        // The pairing code validator wants 26 symbols; wrong_code has 26.
        if let Ok(config) = config {
            let stop = std::sync::Arc::new(std::sync::atomic::AtomicBool::new(false));
            let _ = worker_net::run_worker_session(&config, stop);
        }
        assert!(wait_for(&mut state, Duration::from_secs(5), |s| {
            s.activity
                .iter()
                .any(|line| line.contains("Pairing rejected"))
        }));
        assert!(state.workers.is_empty());
        state.stop_server();
        let _ = std::fs::remove_dir_all(work_dir);
    }
}
