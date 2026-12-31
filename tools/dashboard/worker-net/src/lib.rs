//! Secure private-LAN connection layer between the FastCi dashboard
//! (controller) and remote build workers.
//!
//! The crate is self-contained, uses only pure-Rust dependencies (Noise via
//! `snow`) and exposes two sides:
//!
//! * [`Server`] — runs on the controller, accepts authenticated workers,
//!   tracks them, emits [`ServerEvent`]s on an `mpsc` channel and dispatches
//!   [`JobSpec`]s to specific or idle role-compatible workers.
//! * [`run_worker`] / [`WorkerHandle`] — runs on a remote machine, connects
//!   with a pairing code (and optional controller key pin), executes jobs
//!   without a shell in fresh scratch directories, streams output and
//!   reconnects with backoff until stopped.
//!
//! See `README.md` for the protocol, threat model and pairing flow.
//!
//! # Example: controller
//!
//! ```no_run
//! use std::sync::mpsc::Receiver;
//! use worker_net::{JobSpec, Server, ServerConfig, ServerEvent, ServerIdentity, WorkerRole};
//!
//! # fn main() -> Result<(), worker_net::Error> {
//! let identity = ServerIdentity::load_or_create("controller.key")?;
//! let (server, events): (Server, Receiver<ServerEvent>) =
//!     Server::start(ServerConfig::recommended(identity))?;
//! println!("pairing code: {}", server.pairing_code());
//! println!("fingerprint:  {}", server.fingerprint());
//!
//! // Later, once a worker is connected:
//! let _job_id = server.dispatch_to_idle(
//!     JobSpec::new(WorkerRole::Compile, "cargo").args(["build", "--release"]),
//! )?;
//! for event in events.try_iter() {
//!     match event {
//!         ServerEvent::JobOutput { data, .. } => print!("{data}"),
//!         ServerEvent::JobFinished { result, .. } => println!("finished: {result:?}"),
//!         _ => {}
//!     }
//! }
//! server.stop();
//! # Ok(())
//! # }
//! ```
//!
//! # Example: worker
//!
//! ```no_run
//! use std::collections::BTreeMap;
//! use std::sync::atomic::AtomicBool;
//! use std::sync::Arc;
//! use worker_net::{run_worker, WorkerConfig, WorkerIdentity, WorkerRole};
//!
//! # fn main() -> Result<(), worker_net::Error> {
//! let identity = WorkerIdentity::load_or_create("worker.key")?;
//! let mut config = WorkerConfig::new(
//!     "192.168.1.20:8788".parse().unwrap(),
//!     "XXXX-XXXX-XXXX-XXXX-XXXX-XXXX-XX",
//!     "mac-mini-m2",
//!     vec![WorkerRole::Compile, WorkerRole::Publish],
//!     "/tmp/fastci-worker",
//! )?
//! .with_identity(identity);
//! config.capabilities = vec!["xcode".into(), "rust".into()];
//! config.labels = BTreeMap::from([("arch".into(), "arm64".into())]);
//! // config.pinned_server_key = Some(server_fingerprint);
//!
//! let stop = Arc::new(AtomicBool::new(false));
//! run_worker(config, stop)?;
//! # Ok(())
//! # }
//! ```

#![forbid(unsafe_code)]

use std::sync::{Mutex, MutexGuard};

pub mod crypto;
pub mod error;
pub mod protocol;
pub mod server;
pub mod types;
pub mod worker;

pub use crypto::{
    fingerprint_for_public_key, fingerprint_hex_for_public_key, generate_pairing_code,
    generate_worker_id, is_valid_pairing_code, is_valid_pin, normalize_pairing_code, pin_matches,
    try_generate_pairing_code, ServerIdentity, StaticKey, WorkerIdentity, NOISE_PATTERN,
    PAIRING_CODE_BYTES, PAIRING_CODE_LEN,
};
pub use error::{Error, Result};
pub use protocol::{
    ClientMessage, ServerMessage, HANDSHAKE_MAX_FRAME_LEN, MAX_FRAME_LEN, MAX_NOISE_MESSAGE_LEN,
    MAX_PLAINTEXT_LEN, MAX_TRANSPORT_FRAME_LEN, MIN_FRAME_LEN,
};
pub use server::{
    Server, ServerConfig, DEFAULT_MAX_JOB_OUTPUT_BYTES, DEFAULT_SERVER_BIND,
    MAX_JOB_OUTPUT_BYTES_LIMIT,
};
pub use types::{
    CurrentJob, JobAssignment, JobResult, JobSpec, OutputStream, ServerEvent, WorkerEvent,
    WorkerRegistration, WorkerRole, WorkerSnapshot, DEFAULT_JOB_TIMEOUT_MS, MAX_ARGS,
    MAX_ARGS_TOTAL_BYTES, MAX_ARG_LEN, MAX_ENV_KEY_LEN, MAX_ENV_TOTAL_BYTES, MAX_ENV_VALUE_LEN,
    MAX_ENV_VARS, MAX_JOB_TIMEOUT_MS, MAX_PROGRAM_LEN,
};
pub use worker::{run_worker, run_worker_observed, run_worker_session, WorkerConfig, WorkerHandle};

/// Locks a mutex, recovering the guard if another thread panicked while holding
/// it. The server and worker keep shared state small and panic-free while
/// holding locks, so poison recovery avoids cascading failures.
pub(crate) fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex
        .lock()
        .unwrap_or_else(|poisoned| poisoned.into_inner())
}
