//! Public domain types shared by the controller, the worker and the UI.

use std::collections::BTreeMap;
use std::fmt;
use std::net::SocketAddr;
use std::str::FromStr;
use std::time::{SystemTime, UNIX_EPOCH};

use serde::{Deserialize, Serialize};

use crate::error::{Error, Result};

/// Maximum accepted program length in bytes.
pub const MAX_PROGRAM_LEN: usize = 1024;
/// Maximum number of arguments in one job.
pub const MAX_ARGS: usize = 256;
/// Maximum length of a single argument in bytes.
pub const MAX_ARG_LEN: usize = 8192;
/// Maximum total size of all arguments in bytes.
pub const MAX_ARGS_TOTAL_BYTES: usize = 16 * 1024;
/// Maximum number of explicit environment variables in one job.
pub const MAX_ENV_VARS: usize = 128;
/// Maximum length of an environment variable name in bytes.
pub const MAX_ENV_KEY_LEN: usize = 128;
/// Maximum length of one environment variable value in bytes.
pub const MAX_ENV_VALUE_LEN: usize = 8192;
/// Maximum total size of all environment keys and values in bytes.
pub const MAX_ENV_TOTAL_BYTES: usize = 16 * 1024;
/// Maximum job timeout (24 hours).
pub const MAX_JOB_TIMEOUT_MS: u64 = 24 * 60 * 60 * 1000;
/// Default job timeout used by [`JobSpec::new`].
pub const DEFAULT_JOB_TIMEOUT_MS: u64 = 60_000;

/// A build worker can compile and/or publish artifacts.
///
/// A single worker may advertise both roles. Jobs carry exactly one role and a
/// worker refuses any job whose role it does not advertise.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum WorkerRole {
    /// Compile / build jobs.
    Compile,
    /// Publish / release jobs.
    Publish,
}

impl WorkerRole {
    /// Both roles in deterministic order.
    pub const ALL: [WorkerRole; 2] = [WorkerRole::Compile, WorkerRole::Publish];

    /// Lowercase wire / display name.
    pub const fn as_str(self) -> &'static str {
        match self {
            WorkerRole::Compile => "compile",
            WorkerRole::Publish => "publish",
        }
    }
}

impl fmt::Display for WorkerRole {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.as_str())
    }
}

impl FromStr for WorkerRole {
    type Err = Error;

    fn from_str(value: &str) -> Result<Self> {
        match value.trim().to_ascii_lowercase().as_str() {
            "compile" => Ok(WorkerRole::Compile),
            "publish" => Ok(WorkerRole::Publish),
            other => Err(Error::InvalidConfig(format!(
                "unknown worker role `{other}` (expected `compile` or `publish`)"
            ))),
        }
    }
}

/// Which output stream a chunk came from.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum OutputStream {
    /// Standard output.
    Stdout,
    /// Standard error.
    Stderr,
}

impl fmt::Display for OutputStream {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            OutputStream::Stdout => f.write_str("stdout"),
            OutputStream::Stderr => f.write_str("stderr"),
        }
    }
}

/// A command the controller wants a worker to execute.
///
/// The program is executed directly, never through an implicit shell. Use an
/// explicit shell (for example `sh -c ...` or `cmd /C ...`) if shell features
/// are required. The worker runs the command in a fresh per-job scratch
/// directory with a sanitized environment plus the explicit `env` map.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct JobSpec {
    /// Role the executing worker must provide.
    pub role: WorkerRole,
    /// Executable to run. Must not be empty or whitespace-only.
    pub program: String,
    /// Arguments passed verbatim to the program.
    #[serde(default)]
    pub args: Vec<String>,
    /// Explicit environment variables for the job (in addition to a minimal
    /// platform allow-list inherited from the worker process).
    #[serde(default)]
    pub env: BTreeMap<String, String>,
    /// Wall-clock timeout in milliseconds. Must be in `1..=MAX_JOB_TIMEOUT_MS`.
    pub timeout_ms: u64,
}

impl JobSpec {
    /// Creates a job with no arguments, no extra environment and the default
    /// 60 second timeout.
    pub fn new(role: WorkerRole, program: impl Into<String>) -> Self {
        Self {
            role,
            program: program.into(),
            args: Vec::new(),
            env: BTreeMap::new(),
            timeout_ms: DEFAULT_JOB_TIMEOUT_MS,
        }
    }

    /// Appends one argument.
    pub fn arg(mut self, arg: impl Into<String>) -> Self {
        self.args.push(arg.into());
        self
    }

    /// Appends several arguments.
    pub fn args<I, S>(mut self, args: I) -> Self
    where
        I: IntoIterator<Item = S>,
        S: Into<String>,
    {
        self.args.extend(args.into_iter().map(Into::into));
        self
    }

    /// Adds or replaces an explicit environment variable.
    pub fn env(mut self, key: impl Into<String>, value: impl Into<String>) -> Self {
        self.env.insert(key.into(), value.into());
        self
    }

    /// Sets the timeout in milliseconds.
    pub fn timeout_ms(mut self, timeout_ms: u64) -> Self {
        self.timeout_ms = timeout_ms;
        self
    }

    /// Validates all fields and resource limits.
    pub fn validate(&self) -> Result<()> {
        self.validate_reason().map_err(Error::InvalidJob)
    }

    pub(crate) fn validate_reason(&self) -> std::result::Result<(), String> {
        if self.program.trim().is_empty() {
            return Err("program must not be empty".to_string());
        }
        if self.program.len() > MAX_PROGRAM_LEN {
            return Err(format!(
                "program is too long ({} bytes, maximum is {MAX_PROGRAM_LEN})",
                self.program.len()
            ));
        }
        if self.program.contains('\0') {
            return Err("program must not contain NUL bytes".to_string());
        }
        if self.args.len() > MAX_ARGS {
            return Err(format!(
                "too many arguments ({} > {MAX_ARGS})",
                self.args.len()
            ));
        }
        let mut args_bytes = 0usize;
        for (index, arg) in self.args.iter().enumerate() {
            if arg.contains('\0') {
                return Err(format!("argument {index} contains a NUL byte"));
            }
            if arg.len() > MAX_ARG_LEN {
                return Err(format!(
                    "argument {index} is too long ({} bytes, maximum is {MAX_ARG_LEN})",
                    arg.len()
                ));
            }
            args_bytes = args_bytes
                .checked_add(arg.len())
                .ok_or_else(|| "arguments are too large".to_string())?;
        }
        if args_bytes > MAX_ARGS_TOTAL_BYTES {
            return Err(format!(
                "arguments are too large ({args_bytes} bytes, maximum is {MAX_ARGS_TOTAL_BYTES})"
            ));
        }

        if self.env.len() > MAX_ENV_VARS {
            return Err(format!(
                "too many environment variables ({} > {MAX_ENV_VARS})",
                self.env.len()
            ));
        }
        let mut env_bytes = 0usize;
        for (key, value) in &self.env {
            if key.is_empty() {
                return Err("environment variable names must not be empty".to_string());
            }
            if key.len() > MAX_ENV_KEY_LEN {
                return Err(format!(
                    "environment variable name is too long ({} bytes, maximum is {MAX_ENV_KEY_LEN})",
                    key.len()
                ));
            }
            if key.contains('\0') || key.contains('=') {
                return Err(format!(
                    "environment variable name `{key}` contains a forbidden character"
                ));
            }
            if value.contains('\0') {
                return Err(format!(
                    "environment variable `{key}` contains a NUL byte in its value"
                ));
            }
            if value.len() > MAX_ENV_VALUE_LEN {
                return Err(format!(
                    "environment variable `{key}` value is too long ({} bytes, maximum is {MAX_ENV_VALUE_LEN})",
                    value.len()
                ));
            }
            env_bytes = env_bytes
                .checked_add(key.len() + value.len())
                .ok_or_else(|| "environment variables are too large".to_string())?;
        }
        if env_bytes > MAX_ENV_TOTAL_BYTES {
            return Err(format!(
                "environment variables are too large ({env_bytes} bytes, maximum is {MAX_ENV_TOTAL_BYTES})"
            ));
        }

        if self.timeout_ms == 0 {
            return Err("timeout_ms must be greater than zero".to_string());
        }
        if self.timeout_ms > MAX_JOB_TIMEOUT_MS {
            return Err(format!(
                "timeout_ms is too large ({} > {MAX_JOB_TIMEOUT_MS})",
                self.timeout_ms
            ));
        }
        Ok(())
    }
}

/// A job as sent over the wire: a [`JobSpec`] plus the controller-assigned id.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct JobAssignment {
    /// Unique id assigned by the controller.
    pub job_id: String,
    /// Role required for this job.
    pub role: WorkerRole,
    /// Executable to run.
    pub program: String,
    /// Arguments passed verbatim.
    #[serde(default)]
    pub args: Vec<String>,
    /// Explicit environment variables.
    #[serde(default)]
    pub env: BTreeMap<String, String>,
    /// Timeout in milliseconds.
    pub timeout_ms: u64,
}

impl JobAssignment {
    pub(crate) fn to_spec(&self) -> JobSpec {
        JobSpec {
            role: self.role,
            program: self.program.clone(),
            args: self.args.clone(),
            env: self.env.clone(),
            timeout_ms: self.timeout_ms,
        }
    }
}

/// Information a worker sends when it registers.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct WorkerRegistration {
    /// Stable worker id chosen by the worker (persist it if stable identity matters).
    pub worker_id: String,
    /// Human-friendly worker name shown in the dashboard.
    pub name: String,
    /// Roles this worker is allowed to execute. Must contain at least one role.
    pub roles: Vec<WorkerRole>,
    /// Free-form capabilities (tools, SDKs, architectures, ...).
    #[serde(default)]
    pub capabilities: Vec<String>,
    /// Free-form key/value labels.
    #[serde(default)]
    pub labels: BTreeMap<String, String>,
}

impl WorkerRegistration {
    /// Validates the registration fields and collection bounds.
    pub fn validate(&self) -> Result<()> {
        self.validate_reason().map_err(Error::InvalidConfig)
    }

    pub(crate) fn validate_reason(&self) -> std::result::Result<(), String> {
        if !is_valid_worker_id(&self.worker_id) {
            return Err(
                "worker_id must be 1-64 characters of ASCII letters, digits, `.`, `_`, `-` or `:`"
                    .to_string(),
            );
        }
        if self.name.trim().is_empty() {
            return Err("worker name must not be empty".to_string());
        }
        if self.name.len() > 128 {
            return Err("worker name is too long (maximum is 128 bytes)".to_string());
        }
        if self.name.chars().any(|c| c.is_control()) {
            return Err("worker name must not contain control characters".to_string());
        }
        if self.roles.is_empty() {
            return Err("worker must advertise at least one role".to_string());
        }
        if self.roles.len() > WorkerRole::ALL.len() {
            return Err("worker advertises duplicate roles".to_string());
        }
        if self.capabilities.len() > 64 {
            return Err("too many capabilities (maximum is 64)".to_string());
        }
        for capability in &self.capabilities {
            if capability.trim().is_empty() {
                return Err("capabilities must not be empty strings".to_string());
            }
            if capability.len() > 128 {
                return Err("capability is too long (maximum is 128 bytes)".to_string());
            }
            if capability.chars().any(|c| c.is_control()) {
                return Err("capabilities must not contain control characters".to_string());
            }
        }
        if self.labels.len() > 64 {
            return Err("too many labels (maximum is 64)".to_string());
        }
        for (key, value) in &self.labels {
            if key.trim().is_empty() || key.len() > 64 {
                return Err("label keys must be 1-64 non-blank characters".to_string());
            }
            if value.len() > 256 {
                return Err("label values must be at most 256 bytes".to_string());
            }
            if key.chars().any(|c| c.is_control()) || value.chars().any(|c| c.is_control()) {
                return Err("labels must not contain control characters".to_string());
            }
        }
        Ok(())
    }

    /// Returns a deterministic copy (sorted, de-duplicated roles and capabilities).
    pub(crate) fn canonicalized(&self) -> Self {
        let mut roles = self.roles.clone();
        roles.sort();
        roles.dedup();
        let mut capabilities = self.capabilities.clone();
        capabilities.sort();
        capabilities.dedup();
        Self {
            worker_id: self.worker_id.clone(),
            name: self.name.clone(),
            roles,
            capabilities,
            labels: self.labels.clone(),
        }
    }
}

/// Returns `true` for an acceptable worker id.
pub(crate) fn is_valid_worker_id(value: &str) -> bool {
    (1..=64).contains(&value.len())
        && value
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'.' | b'_' | b'-' | b':'))
}

/// Result of one executed job, produced by the worker.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct JobResult {
    /// Job id copied from the assignment.
    pub job_id: String,
    /// Process exit code when the process could be waited for.
    pub exit_code: Option<i32>,
    /// Wall-clock execution time in milliseconds.
    pub duration_ms: u64,
    /// `true` when the process was killed because its timeout expired.
    pub timed_out: bool,
    /// `true` when at least one output chunk was dropped because of the size limit.
    pub output_truncated: bool,
    /// Spawn/cancellation/timeout error, if any.
    pub error: Option<String>,
}

impl JobResult {
    /// A job succeeded only when it exited with code 0, did not time out and
    /// reported no error.
    pub fn is_success(&self) -> bool {
        self.error.is_none() && !self.timed_out && self.exit_code == Some(0)
    }
}

/// The job a worker is currently executing.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct CurrentJob {
    /// Job id.
    pub job_id: String,
    /// Role required by the job.
    pub role: WorkerRole,
    /// Executable being run.
    pub program: String,
    /// Controller wall-clock timestamp (milliseconds since the Unix epoch) when
    /// the job was dispatched.
    pub started_at_ms: u64,
}

/// Thread-safe snapshot of a connected worker.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct WorkerSnapshot {
    /// Stable worker id.
    pub id: String,
    /// Human-friendly name.
    pub name: String,
    /// Advertised roles in deterministic order.
    pub roles: Vec<WorkerRole>,
    /// Advertised capabilities in deterministic order.
    pub capabilities: Vec<String>,
    /// Advertised labels.
    pub labels: BTreeMap<String, String>,
    /// Remote TCP address (`ip:port`) of the worker connection.
    pub remote_addr: String,
    /// Fingerprint of the worker's static Noise key.
    pub fingerprint: String,
    /// Unix timestamp in milliseconds when the worker registered.
    pub connected_at_ms: u64,
    /// Unix timestamp in milliseconds of the last authenticated message.
    pub last_seen_ms: u64,
    /// `true` while a job is assigned to the worker.
    pub busy: bool,
    /// The job currently assigned to the worker, if any.
    pub current_job: Option<CurrentJob>,
    /// Jobs that finished successfully (exit code 0, no error).
    pub jobs_succeeded: u64,
    /// Jobs that finished with a non-zero exit code or an error (not timeouts).
    pub jobs_failed: u64,
    /// Jobs killed because their timeout expired.
    pub jobs_timed_out: u64,
    /// Assigned jobs that the worker refused.
    pub jobs_rejected: u64,
}

/// Events emitted by the controller for the UI.
///
/// Events are delivered through the [`std::sync::mpsc::Receiver`] returned by
/// [`Server::start`](crate::Server::start). Snapshots are always updated before
/// an event describing them is sent.
#[derive(Clone, Debug)]
pub enum ServerEvent {
    /// A worker completed the Noise handshake and registered.
    WorkerConnected {
        /// Snapshot of the newly registered worker.
        worker: WorkerSnapshot,
    },
    /// A worker's snapshot changed (busy state, counters, finish, ...).
    WorkerUpdated {
        /// Updated snapshot.
        worker: WorkerSnapshot,
    },
    /// A worker disconnected or was reaped.
    WorkerDisconnected {
        /// Worker id.
        worker_id: String,
        /// Worker name at the time of disconnect.
        name: String,
        /// Why the connection ended.
        reason: String,
    },
    /// A connection failed during the handshake (wrong pairing code, bad pin,
    /// oversized/invalid frame, timeout, ...).
    PairingRejected {
        /// Remote TCP address.
        remote_addr: String,
        /// Non-sensitive reason.
        reason: String,
    },
    /// The channel was authenticated but registration was refused.
    RegistrationRejected {
        /// Remote TCP address.
        remote_addr: String,
        /// Claimed worker id, when known.
        worker_id: Option<String>,
        /// Reason for refusal.
        reason: String,
    },
    /// The pairing code was rotated. Existing authenticated workers stay connected.
    PairingCodeRotated {
        /// Newly active formatted pairing code.
        pairing_code: String,
    },
    /// A job was handed to a worker.
    JobStarted {
        /// Job id.
        job_id: String,
        /// Worker executing the job.
        worker_id: String,
        /// Required role.
        role: WorkerRole,
        /// Program being executed.
        program: String,
    },
    /// A streaming stdout/stderr chunk for a running job.
    JobOutput {
        /// Job id.
        job_id: String,
        /// Worker executing the job.
        worker_id: String,
        /// Source stream.
        stream: OutputStream,
        /// UTF-8 lossy chunk.
        data: String,
    },
    /// A job finished (naturally, on timeout, or because its worker vanished).
    JobFinished {
        /// Job id.
        job_id: String,
        /// Worker that owned the job.
        worker_id: String,
        /// Exit code, duration, timeout/truncation flags and error.
        result: JobResult,
    },
    /// A worker refused an assigned job (for example a role it does not have).
    JobRejected {
        /// Job id.
        job_id: String,
        /// Worker that refused the job.
        worker_id: String,
        /// Reason reported by the worker.
        reason: String,
    },
}

/// Lifecycle notifications for the reconnect loop, useful for CLI logging.
#[derive(Clone, Debug)]
pub enum WorkerEvent {
    /// A connection attempt is about to start.
    Connecting {
        /// Controller address.
        server_addr: SocketAddr,
    },
    /// Handshake and registration succeeded.
    Connected {
        /// Worker id.
        worker_id: String,
        /// Human-friendly worker name.
        worker_name: String,
        /// Fingerprint of the controller's static key.
        server_fingerprint: String,
    },
    /// An established session ended; the worker will reconnect with backoff.
    Disconnected {
        /// Why the session ended.
        reason: String,
    },
    /// A connection attempt failed before registration completed.
    AttemptFailed {
        /// Why the attempt failed.
        error: String,
    },
    /// The reconnect loop is sleeping before the next attempt.
    ReconnectScheduled {
        /// Delay in milliseconds (interruptible by the stop flag).
        delay_ms: u64,
    },
}

/// Milliseconds since the Unix epoch, saturating at `u64::MAX`.
pub(crate) fn now_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis().min(u64::MAX as u128) as u64)
        .unwrap_or(0)
}
