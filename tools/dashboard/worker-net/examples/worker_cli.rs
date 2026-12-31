//! Minimal command-line worker built on `worker-net`.
//!
//! Run with `cargo run --example worker_cli -- --help` for usage.

use std::collections::BTreeMap;
use std::path::PathBuf;
use std::process::ExitCode;
use std::str::FromStr;
use std::sync::atomic::AtomicBool;
use std::sync::Arc;

use worker_net::{run_worker_observed, WorkerConfig, WorkerEvent, WorkerIdentity, WorkerRole};

const USAGE: &str = "\
fastci worker-net example worker

USAGE:
    worker_cli --server <IP:PORT> --code <PAIRING-CODE> --name <NAME>
               --roles <compile,publish> --work-dir <DIR>
               [--pin <FINGERPRINT|PUBLIC-KEY-HEX>]
               [--key-file <FILE>] [--worker-id <ID>]
               [--capability <CAP>]... [--label <KEY=VALUE>]...

OPTIONS:
    --server <IP:PORT>       Controller address (for example 192.168.1.20:8788)
    --code <PAIRING-CODE>    Pairing code shown by the controller
    --name <NAME>            Worker name shown in the dashboard
    --roles <LIST>           Comma-separated roles: compile, publish (or both)
    --work-dir <DIR>         Base directory for fresh per-job scratch directories
    --pin <VALUE>            Optional controller fingerprint (32 hex, optional
                             `blake2s:` prefix) or full public key hex (64 hex)
    --key-file <FILE>        Persist the worker static key here (created on first run)
    --worker-id <ID>         Stable worker id (defaults to a random 128-bit hex id)
    --capability <CAP>       Repeatable capability label advertised to the controller
    --label <KEY=VALUE>      Repeatable key/value label advertised to the controller
    -h, --help               Show this help text";

struct Args {
    server: String,
    code: String,
    name: String,
    roles: Vec<WorkerRole>,
    work_dir: PathBuf,
    pin: Option<String>,
    key_file: Option<PathBuf>,
    worker_id: Option<String>,
    capabilities: Vec<String>,
    labels: BTreeMap<String, String>,
}

fn parse_args() -> Result<Option<Args>, String> {
    let mut server = None;
    let mut code = None;
    let mut name = None;
    let mut roles: Option<Vec<WorkerRole>> = None;
    let mut work_dir = None;
    let mut pin = None;
    let mut key_file = None;
    let mut worker_id = None;
    let mut capabilities = Vec::new();
    let mut labels = BTreeMap::new();

    let mut args = std::env::args().skip(1);
    while let Some(flag) = args.next() {
        let mut value = |what: &str| -> Result<String, String> {
            args.next()
                .ok_or_else(|| format!("missing value for {what}"))
        };
        match flag.as_str() {
            "-h" | "--help" => return Ok(None),
            "--server" => server = Some(value("--server")?),
            "--code" => code = Some(value("--code")?),
            "--name" => name = Some(value("--name")?),
            "--work-dir" => work_dir = Some(PathBuf::from(value("--work-dir")?)),
            "--pin" => pin = Some(value("--pin")?),
            "--key-file" => key_file = Some(PathBuf::from(value("--key-file")?)),
            "--worker-id" => worker_id = Some(value("--worker-id")?),
            "--capability" => capabilities.push(value("--capability")?),
            "--label" => {
                let raw = value("--label")?;
                let (key, val) = raw
                    .split_once('=')
                    .ok_or_else(|| format!("--label expects KEY=VALUE, got `{raw}`"))?;
                labels.insert(key.to_string(), val.to_string());
            }
            "--roles" => {
                let raw = value("--roles")?;
                let mut parsed = Vec::new();
                for part in raw.split(',').filter(|part| !part.trim().is_empty()) {
                    let role = WorkerRole::from_str(part).map_err(|e| e.to_string())?;
                    if !parsed.contains(&role) {
                        parsed.push(role);
                    }
                }
                roles = Some(parsed);
            }
            other => return Err(format!("unknown argument `{other}` (try --help)")),
        }
    }

    let roles = roles.unwrap_or_default();
    if roles.is_empty() {
        return Err("at least one role is required (--roles compile,publish)".to_string());
    }
    Ok(Some(Args {
        server: server.ok_or("--server is required")?,
        code: code.ok_or("--code is required")?,
        name: name.ok_or("--name is required")?,
        roles,
        work_dir: work_dir.ok_or("--work-dir is required")?,
        pin,
        key_file,
        worker_id,
        capabilities,
        labels,
    }))
}

fn run() -> Result<(), String> {
    let Some(args) = parse_args()? else {
        println!("{USAGE}");
        return Ok(());
    };
    let server_addr = args
        .server
        .parse()
        .map_err(|e| format!("invalid --server address `{}`: {e}", args.server))?;

    let mut config =
        WorkerConfig::new(server_addr, args.code, args.name, args.roles, args.work_dir)
            .map_err(|e| e.to_string())?;
    if let Some(key_file) = args.key_file {
        let identity = WorkerIdentity::load_or_create(&key_file).map_err(|e| e.to_string())?;
        config = config.with_identity(identity);
    }
    if let Some(worker_id) = args.worker_id {
        config.worker_id = worker_id;
    }
    if let Some(pin) = args.pin {
        config = config.with_pinned_server_key(pin);
    }
    config.capabilities = args.capabilities;
    config.labels = args.labels;

    println!(
        "worker `{}` ({}) starting; controller {}",
        config.name, config.worker_id, config.server_addr
    );
    let stop = Arc::new(AtomicBool::new(false));
    run_worker_observed(config, stop, |event| match event {
        WorkerEvent::Connecting { server_addr } => {
            println!("[worker] connecting to {server_addr} ...");
        }
        WorkerEvent::Connected {
            worker_id,
            worker_name,
            server_fingerprint,
        } => {
            println!(
                "[worker] registered `{worker_name}` as {worker_id}; controller fingerprint {server_fingerprint}"
            );
        }
        WorkerEvent::Disconnected { reason } => {
            eprintln!("[worker] disconnected: {reason}");
        }
        WorkerEvent::AttemptFailed { error } => {
            eprintln!("[worker] attempt failed: {error}");
        }
        WorkerEvent::ReconnectScheduled { delay_ms } => {
            eprintln!("[worker] reconnecting in {delay_ms} ms");
        }
    })
    .map_err(|e| e.to_string())
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(message) => {
            eprintln!("error: {message}");
            ExitCode::from(2)
        }
    }
}
