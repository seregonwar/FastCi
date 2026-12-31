//! Error type shared by the controller, worker client and protocol layer.

use std::io::ErrorKind;
use std::time::Duration;

use thiserror::Error;

use crate::types::WorkerRole;

/// Result alias used throughout the crate.
pub type Result<T> = std::result::Result<T, Error>;

/// Every fallible operation in `worker-net` returns this error.
#[derive(Debug, Error)]
pub enum Error {
    /// Underlying socket or filesystem error.
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),

    /// JSON (de)serialization error while producing or consuming a message.
    #[error("serialization error: {0}")]
    Json(#[from] serde_json::Error),

    /// Error reported by the Noise implementation.
    #[error("Noise protocol error: {0}")]
    Noise(#[from] snow::Error),

    /// The operating system random number generator failed.
    #[error("random number generator failed: {0}")]
    Random(String),

    /// A static identity key or identity file was invalid.
    #[error("identity error: {0}")]
    Identity(String),

    /// A server or worker configuration value was invalid.
    #[error("invalid configuration: {0}")]
    InvalidConfig(String),

    /// A job specification was invalid and was not dispatched or accepted.
    #[error("invalid job: {0}")]
    InvalidJob(String),

    /// A frame declared or produced more bytes than the configured limit.
    #[error("frame of {len} bytes exceeds limit of {max} bytes")]
    FrameTooLarge {
        /// Size requested or declared by the peer.
        len: usize,
        /// Maximum accepted size.
        max: usize,
    },

    /// A frame was malformed (empty, truncated, wrong direction/type, ...).
    #[error("invalid frame: {0}")]
    InvalidFrame(String),

    /// The peer closed the connection cleanly at a frame boundary.
    #[error("connection closed")]
    ConnectionClosed,

    /// A recoverable read timeout expired before any byte of a frame arrived.
    ///
    /// This is used by the worker reader loop to poll the stop flag and the
    /// server liveness timer. Callers should treat it as "try again".
    #[error("operation timed out")]
    Timeout,

    /// The Noise handshake did not finish before its deadline.
    #[error("handshake timed out")]
    HandshakeTimeout,

    /// The pairing code was wrong, or the handshake failed authentication.
    ///
    /// The string is a short, non-sensitive reason. The message itself is
    /// wrapped with the `pairing rejected:` prefix by [`Display`](std::fmt::Display).
    #[error("pairing rejected: {0}")]
    PairingRejected(String),

    /// The server presented a static key that does not match the configured pin.
    #[error("server key fingerprint mismatch: expected {expected}, got {actual}")]
    FingerprintMismatch {
        /// The pin configured by the worker.
        expected: String,
        /// Fingerprint of the key the server actually presented.
        actual: String,
    },

    /// The server refused registration after the encrypted channel was up.
    #[error("registration rejected ({code}): {message}")]
    RegistrationRejected {
        /// Stable machine-readable reason code.
        code: String,
        /// Human-readable explanation.
        message: String,
    },

    /// No connected worker has the requested id.
    #[error("worker `{0}` is not connected")]
    WorkerNotConnected(String),

    /// The addressed worker is already executing a job.
    #[error("worker `{worker_id}` is busy")]
    WorkerBusy {
        /// Worker that is busy.
        worker_id: String,
    },

    /// The addressed worker does not provide the role required by the job.
    #[error("worker `{worker_id}` does not provide the `{role}` role")]
    RoleMismatch {
        /// Worker that was addressed.
        worker_id: String,
        /// Role required by the job.
        role: WorkerRole,
    },

    /// No idle connected worker provides the required role.
    #[error("no idle worker provides the `{0}` role")]
    NoEligibleWorker(WorkerRole),

    /// The server has been stopped and no longer accepts work.
    #[error("server is stopped")]
    ServerStopped,

    /// The peer sent data that could not be decrypted or decoded.
    #[error("protocol error: {0}")]
    Protocol(String),
}

impl Error {
    /// Returns `true` when the error was caused by a read/write timeout.
    ///
    /// `handshake_timeout` is deliberately not ignored by the worker reader
    /// loop; it is only recoverable where explicitly handled.
    pub fn is_timeout(&self) -> bool {
        match self {
            Error::Timeout => true,
            Error::Io(e) => matches!(e.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut),
            _ => false,
        }
    }
}

/// Human-readable duration formatting used in timeout error messages.
pub(crate) fn format_duration(d: Duration) -> String {
    if d.subsec_millis() == 0 {
        format!("{}s", d.as_secs())
    } else {
        format!("{}ms", d.as_millis())
    }
}
