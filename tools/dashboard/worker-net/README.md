# worker-net

`worker-net` is the secure private-LAN connection layer between the FastCi
dashboard (the **controller**) and remote build machines (the **workers**, for
example a Mac compile worker or a separate publish worker).

It is a self-contained, pure-Rust library crate at `tools/dashboard/worker-net`.
The GPUI dashboard can depend on it with a path dependency; the crate does not
depend on GPUI, Tokio, OpenSSL or any C build tooling.

```toml
[dependencies]
worker-net = { path = "worker-net" }
```

## What it provides

- **Authenticated, encrypted transport** using Noise
  `Noise_XXpsk3_25519_ChaChaPoly_BLAKE2s` from the pure-Rust `snow` crate.
- **Out-of-band pairing code**: 128 bits of OS randomness rendered as 26
  Crockford Base32 symbols, grouped as `XXXX-XXXX-XXXX-XXXX-XXXX-XXXX-XX`.
- **Persistent identities**: a controller static key and a per-worker static
  key, with `load_or_create` helpers. The worker can pin the controller's
  fingerprint or full public key.
- **Controller server** (`Server`): background accept loop, per-connection
  threads, heartbeats/reaping, thread-safe snapshots, `mpsc` events for the UI,
  pairing code rotation and role-aware job dispatch.
- **Worker client** (`run_worker`, `run_worker_session`, `WorkerHandle`):
  blocking or background operation, reconnect with interruptible backoff,
  streaming output, timeouts and role enforcement.
- **Safer job execution**: no implicit shell, fresh per-job scratch directory,
  sanitized environment, output and frame limits, kill on timeout.
- **Documented limits** and a comprehensive test suite (unit, integration and
  doc tests).

## Quick start

### Controller / UI side

```rust
use std::sync::mpsc::Receiver;
use worker_net::{JobSpec, Server, ServerConfig, ServerEvent, ServerIdentity, WorkerRole};

fn main() -> Result<(), worker_net::Error> {
    // Persist this file; it is the controller's long-term static key.
    let identity = ServerIdentity::load_or_create("controller.key")?;
    // Listens on 0.0.0.0:8788. Use ServerConfig::new(addr, identity) for another bind address.
    let (server, events): (Server, Receiver<ServerEvent>) =
        Server::start(ServerConfig::recommended(identity))?;

    println!("pairing code: {}", server.pairing_code());
    println!("fingerprint:  {}", server.fingerprint());
    println!("public key:   {}", server.public_key_hex());

    // Show the pairing code out of band, then wait until a worker registers...
    // let _job = server.dispatch_to_idle(
    //     JobSpec::new(WorkerRole::Compile, "cargo").args(["build", "--release"]),
    // )?;

    // Drain UI events (non-blocking). In GPUI, do this on a UI tick or move the
    // Receiver to a bridge thread that forwards into the UI's channel.
    for event in events.try_iter() {
        match event {
            ServerEvent::WorkerConnected { worker } => {
                println!("worker {} connected as {:?}", worker.name, worker.roles);
            }
            ServerEvent::JobOutput { job_id, data, .. } => println!("[{job_id}] {data}"),
            ServerEvent::JobFinished { job_id, result, .. } => {
                println!("[{job_id}] finished: {result:?}");
            }
            _ => {}
        }
    }

    server.stop(); // also called by Drop; wakes and joins every thread
    Ok(())
}
```

`server.workers()` returns sorted `WorkerSnapshot`s at any time, so the UI can
render from snapshots and use events as change notifications.

### Worker side

```rust
use std::sync::atomic::AtomicBool;
use std::sync::Arc;
use worker_net::{run_worker, WorkerConfig, WorkerIdentity, WorkerRole};

fn main() -> Result<(), worker_net::Error> {
    let identity = WorkerIdentity::load_or_create("worker.key")?;
    let mut config = WorkerConfig::new(
        "192.168.1.20:8788".parse().unwrap(),
        "7K3M-9Q2A-XV4T-0B6H-1N8P-5RJC-2D",
        "mac-mini-m2",
        vec![WorkerRole::Compile, WorkerRole::Publish],
        "/tmp/fastci-worker",
    )?
    .with_identity(identity);

    config.capabilities = vec!["xcode".into(), "rust".into()];
    config.labels.insert("arch".into(), "arm64".into());
    // config.pinned_server_key = Some(server_fingerprint.to_string());

    let stop = Arc::new(AtomicBool::new(false));
    run_worker(config, stop)?; // reconnects with backoff until stop is set
    Ok(())
}
```

For a GPUI-owned background worker use `WorkerHandle::spawn(config)` and call
`request_stop()` (non-blocking) or `stop()` (joins). Dropping the handle stops
and joins the thread.

### Example CLI worker

The crate ships a compiling example at `examples/worker_cli.rs`:

```powershell
# Inside tools/dashboard/worker-net (add cargo to PATH on Windows if needed)
cargo run --example worker_cli -- `
  --server 192.168.1.20:8788 `
  --code "7K3M-9Q2A-XV4T-0B6H-1N8P-5RJC-2D" `
  --name "mac-mini-m2" `
  --roles compile,publish `
  --work-dir "C:\fastci-worker" `
  --pin "A1B2-C3D4-E5F6-0123-4567-89AB-CDEF-0123" `
  --key-file "worker.key" `
  --worker-id "mac-mini-m2" `
  --capability xcode --capability rust `
  --label arch=arm64
```

On Unix use the same flags on one line. The example loads or creates the
worker key, prints lifecycle events (`Connected`, `Disconnected`,
`AttemptFailed`, `ReconnectScheduled`) and runs until interrupted. A production
CLI would wire `stop` to a signal handler or management command.

## Roles and job dispatch

A worker advertises one or both roles in its registration:

| Role | Meaning |
|------|---------|
| `WorkerRole::Compile` | Compile / build jobs |
| `WorkerRole::Publish` | Publish / release jobs |

A job (`JobSpec`) carries exactly one role.

- `Server::dispatch_job(worker_id, spec)` addresses a specific worker. It fails
  without sending anything with `WorkerNotConnected`, `RoleMismatch` (worker
  does not advertise the role) or `WorkerBusy` (worker already has a job).
- `Server::dispatch_to_idle(spec)` picks an idle worker that advertises the
  job's role. Among several candidates it picks the longest-connected one
  (smallest `connected_at_ms`, worker id as tie-breaker), so it is
  deterministic. If none is idle with that role it returns
  `NoEligibleWorker(role)`.
- There is no server-side job queue: the dashboard decides what to do when no
  eligible worker is idle.
- The worker enforces the same rules independently. A job whose role the
  worker lacks, a job arriving while it is busy, a malformed job id or an
  invalid spec (including an empty program) is answered with `JobRejected`
  without spawning a process. The server emits `JobRejected`, clears the busy
  state and increments `jobs_rejected`.
- Each worker executes at most one job at a time. Output, completion and
  heartbeats are multiplexed over the single encrypted connection.

Worker timing counters in `WorkerSnapshot` are cumulative:

- `jobs_succeeded`: exit code 0, no error, not timed out.
- `jobs_timed_out`: killed because `timeout_ms` expired (counted separately,
  not in `jobs_failed`).
- `jobs_failed`: finished with non-zero exit code or a spawn/wait error.
- `jobs_rejected`: jobs refused by the worker.

## Job execution semantics

A `JobSpec` contains `role`, `program`, `args`, an explicit `env` map and
`timeout_ms` (default 60,000; allowed range `1..=86_400_000`, i.e. 24 hours).
Validation limits: program ≤ 1 KiB, ≤ 256 args (≤ 8 KiB each, ≤ 16 KiB total),
≤ 128 env vars (names ≤ 128 bytes, values ≤ 8 KiB, ≤ 16 KiB total); NUL bytes
and `=` in variable names are rejected; control characters are rejected in
registration metadata.

- **Empty program:** denied. The controller's `dispatch_job` /
  `dispatch_to_idle` return `Error::InvalidJob("program must not be empty")`
  before any state change or event. A worker receiving such a job over the
  wire rejects it with `JobRejected`.
- **No implicit shell:** the worker runs `Command::new(program).args(args)`
  directly. Shell syntax only works if the controller explicitly asks for a
  shell (`sh -c ...`, `cmd /C ...`).
- **Fresh scratch directory:** each job gets `work_dir/job-<sanitized-job-id>-<random>`
  created with `create_dir_all(work_dir)` + `create_dir(...)`, set as the child's
  working directory, and removed after the job finishes (best effort).
- **Sanitized environment:** the child environment starts empty
  (`env_clear()`), then inherits only a minimal allow-list from the worker
  process, then applies the explicit `JobSpec::env` map (which may override
  allow-listed names):
  - Windows: `PATH`, `PATHEXT`, `SystemRoot`, `WINDIR`, `COMSPEC`, `TEMP`,
    `TMP`, `USERPROFILE`, `HOME`, `OS`, `NUMBER_OF_PROCESSORS`,
    `PROCESSOR_ARCHITECTURE`.
  - Other platforms: `PATH`, `HOME`, `TMPDIR`, `TMP`, `TEMP`, `USER`, `LOGNAME`,
    `LANG`, `LC_ALL`, `LC_CTYPE`, `TZ`.
  Secrets such as cloud tokens or SSH agent variables in the worker's own
  environment are therefore not inherited. Windows jobs are spawned with
  `CREATE_NO_WINDOW`.
- **Standard streams:** stdin is `Stdio::null()`. Stdout and stderr are piped
  and read concurrently by two reader threads in chunks (up to 8 KiB, smaller
  if `max_frame_len` is configured low). Chunks are sent as
  `ClientMessage::JobOutput` with job id and stream, relayed as
  `ServerEvent::JobOutput` with worker id, and converted to text with
  `String::from_utf8_lossy`. Multi-byte UTF-8 sequences split at a chunk
  boundary can therefore show replacement characters.
- **Timeout and cancellation:** the job thread polls the direct child every
  10 ms. On timeout or cancellation the whole job process tree is terminated
  (SIGKILL to the child's own process group on Unix; `taskkill /T /F` plus a
  kill-on-close Job Object on Windows), the direct child is reaped, the output
  readers are joined and the result reports `timed_out: true` or a
  cancellation error. Descendants that outlive a normally exiting direct
  child are terminated the same way before the readers are joined, so a
  background process holding stdout/stderr open cannot delay `JobFinished`.
  When the worker stops or the session ends, active jobs go through the same
  kill-and-join cleanup before the connection is shut down.
- **Result:** `JobResult { job_id, exit_code: Option<i32>, duration_ms,
  timed_out, output_truncated, error }`. `is_success()` is true only when
  `exit_code == Some(0)`, `timed_out == false` and `error` is `None`.
- **Output limits:** the worker's `max_output_bytes` and the controller's
  `max_job_output_bytes` each bound relayed stdout+stderr bytes per job. Excess
  bytes/chunks are discarded, not buffered; `output_truncated` is set in
  `JobFinished` (the controller ORs its own truncation flag into the worker's
  result). Jobs still succeed if they exit 0.

## Protocol

### Noise handshake

- Pattern: `Noise_XXpsk3_25519_ChaChaPoly_BLAKE2s`.
- Controller static key: `ServerIdentity` (X25519).
- Worker static key: `WorkerIdentity` (X25519), one per worker.
- PSK: 32-byte BLAKE2s-256 digest of
  `"fastci-worker-net/pairing-psk/v1\0" || normalized_pairing_code`.
  The pairing code is not transmitted; only its derived PSK and Noise proofs
  are used. The code itself is the out-of-band bearer secret.

Pairing code format and normalization:

- 16 random bytes (128 bits) from the OS RNG, encoded as 26 Crockford Base32
  symbols (alphabet `0123456789ABCDEFGHJKMNPQRSTVWXYZ`; no `I`, `L`, `O`, `U`),
  with two zero padding bits. The final group has 2 symbols, giving
  `XXXX-XXXX-XXXX-XXXX-XXXX-XXXX-XX`.
- Inputs are normalized by removing `-` and whitespace, uppercasing ASCII
  letters and mapping Crockford-ambiguous `O → 0`, `I/L → 1`.
- A custom string is rejected by configuration validation; codes must be
  26 valid symbols after normalization.

Fingerprints and pins:

- Fingerprint = first 16 bytes (128 bits) of
  `BLAKE2s-256("fastci-worker-net/static-fingerprint/v1\0" || static_public_key)`,
  rendered as 8 groups of 4 uppercase hex characters (`XXXX-XXXX-...`).
- `Server::fingerprint()` and `Server::public_key_hex()` expose the controller
  identity; `WorkerSnapshot::fingerprint` and `StaticKey::fingerprint()` expose
  worker fingerprints.
- `WorkerConfig::pinned_server_key` accepts a 32-hex-character fingerprint
  (dashes, colons, whitespace and an optional `blake2s:` prefix are ignored)
  or the full 64-hex-character controller public key. An invalid pin is a
  configuration error; a valid pin that does not match is
  `Error::FingerprintMismatch`.

Handshake flow (all handshake frames have a deadline of
`handshake_timeout`):

1. Worker connects and sends message 1 (`e`) as frame type `0x01`.
2. Controller responds with message 2 (`e, ee, s, es`) as frame type `0x02`.
   This reveals the controller's static public key to the worker.
3. Worker reads message 2, computes the controller fingerprint, and checks the
   pin if configured. On mismatch it returns `FingerprintMismatch` and closes
   **before writing message 3 or revealing its own static key**.
4. Worker sends message 3 (`s, se, psk`) as frame type `0x01`. The PSK is mixed
   into message 3, so the controller can only authenticate it with the right
   pairing code.
5. Controller reads message 3. On failure (wrong pairing code) it sends a
   plaintext frame type `0x7f` with a short generic reason (`pairing code does
   not match`) and closes; both sides report `Error::PairingRejected`. On
   success it enters transport mode and sends an encrypted
   `fastci-worker-net/handshake-ok/v1` acknowledgement as frame type `0x04`
   (transport nonce 0). The worker decrypts and verifies that acknowledgement
   before considering the handshake complete. If it receives `0x7f` instead,
   it reports `PairingRejected` without attempting decryption.

After the handshake, the worker sends `ClientMessage::Register` as the first
encrypted transport message. The controller validates it and answers with
`ServerMessage::Welcome` (or `ServerMessage::Error` and closes, emitting
`RegistrationRejected`). Duplicate connected `worker_id`s are refused.

Both ends authenticate each other's static keys and prove knowledge of the
pairing code. A rogue controller without the pairing code cannot complete the
handshake (no valid encrypted acknowledgement), so the worker cannot be
tricked into sending even its registration. A worker without the pairing code
is rejected at message 3.

### Framing and limits

Every frame is `u32` big-endian payload length followed by that many payload
bytes. The first payload byte is a frame type:

| Type | Direction | Payload |
|------|-----------|---------|
| `0x01` | worker → controller | Noise handshake message 1 or 3 |
| `0x02` | controller → worker | Noise handshake message 2 |
| `0x04` | controller → worker | encrypted transport message (ciphertext) |
| `0x05` | worker → controller | encrypted transport message (ciphertext) |
| `0x7f` | controller → worker | plaintext UTF-8 handshake error reason (≤ 256 chars) |

Limits:

| Limit | Value | Notes |
|-------|-------|-------|
| Handshake frame | 4,096 bytes total | includes the type byte |
| Hard wire frame ceiling (`MAX_FRAME_LEN`) | 1,048,576 bytes (1 MiB) | declared lengths above the effective limit are rejected from the header before allocating/reading the body |
| Noise transport ciphertext (`MAX_NOISE_MESSAGE_LEN`) | 65,535 bytes | Noise specification limit enforced by `snow` |
| Authenticated transport frame (`MAX_TRANSPORT_FRAME_LEN`) | 65,536 bytes total | type byte + ciphertext; the effective transport limit is `min(config.max_frame_len, 65536)` |
| JSON plaintext in one transport frame (`MAX_PLAINTEXT_LEN`) | 65,519 bytes | ciphertext overhead is a 16-byte Poly1305 tag plus 1 type byte |
| Configurable `max_frame_len` | 1,024 .. 1,048,576 | can only lower the effective limits; both ends default to 1 MiB, so the effective transport limit is 65,536. If you lower it, configure the same (or a lower worker) value on both ends so job/output frames fit. |

Requests larger than the effective limit are rejected with
`Error::FrameTooLarge` (server emits `PairingRejected` during handshake, or
disconnects the worker with a reason afterwards). Zero-length frames,
truncated frames, wrong frame types and frames larger than a single Noise
message are rejected and the connection is closed. Transport plaintext is
always a JSON message; invalid JSON or failed Poly1305 authentication closes
the connection (`Error::Protocol`).

Replay protection comes from Noise transport nonces: every transport message
uses a new nonce in each direction, and a replayed ciphertext fails
authentication. Handshake ephemeral keys come from `snow`'s OS-backed RNG, so
recorded handshakes cannot be replayed into a fresh session either.

Worker read polling uses a socket read timeout of `poll_interval`. A timeout is
recoverable only when it expires before any byte of the next frame; a timeout
or EOF in the middle of a frame is fatal and the worker reconnects, avoiding
stream desynchronization.

### JSON messages

Wire enums (`worker_net::protocol`) use internally tagged JSON
(`{"type": "..."}`):

`ClientMessage` (worker → controller):

- `register` — `WorkerRegistration { worker_id, name, roles, capabilities, labels }`
- `pong` — `{ nonce }`
- `job_accepted` — `{ job_id }`
- `job_rejected` — `{ job_id, reason }`
- `job_output` — `{ job_id, stream: "stdout"|"stderr", data }`
- `job_finished` — `JobResult { job_id, exit_code, duration_ms, timed_out, output_truncated, error }`

`ServerMessage` (controller → worker):

- `welcome` — `{ worker_id, heartbeat_interval_ms }`
- `ping` — `{ nonce }`
- `job` — `JobAssignment { job_id, role, program, args, env, timeout_ms }`
- `error` — `{ code, message }` (registration refusal or fatal notice)

Messages for a job id other than the worker's currently assigned job are
treated as protocol violations; the controller disconnects the worker. This
prevents a confused or malicious worker from injecting output/finish events for
another job.

### Heartbeats, liveness and reconnection

- The controller's monitor thread wakes every `heartbeat_interval` (default
  5 s), removes workers silent for longer than `worker_timeout` (default 20 s;
  must exceed `heartbeat_interval`), and sends `Ping` frames to the rest.
- A worker answers every `Ping` with `Pong`. Any authenticated message updates
  `last_seen_ms`/the worker's liveness timer. If a ping write fails or the
  connection closes, the controller removes the worker (`WorkerDisconnected`).
- If a worker vanishes while a job is assigned, the controller emits a
  synthetic `JobFinished` with `exit_code: None`, `error: Some("worker
  disconnected: <reason>")` before `WorkerDisconnected`, so the UI never shows
  a permanently running job.
- The worker polls at `poll_interval` (default 50 ms). If no authenticated
  controller message arrives for `server_timeout` (default 20 s; must exceed
  `poll_interval`), it closes the session and reconnects. Pings every 5 s keep
  this alive in normal operation.
- `run_worker` / `run_worker_observed` retries failed or ended sessions with
  exponential backoff from `reconnect_min_backoff` (default 250 ms) to
  `reconnect_max_backoff` (default 5 s). The sleep is sliced into ≤ 20 ms
  chunks so `stop` is honored promptly. `WorkerEvent` reports `Connecting`,
  `Connected`, `Disconnected`, `AttemptFailed` and `ReconnectScheduled`.

### Pairing code rotation

`Server::rotate_pairing_code()` generates a fresh 128-bit code, swaps the
handshake PSK atomically and emits `ServerEvent::PairingCodeRotated`. Old codes
fail for new handshakes immediately; already authenticated workers stay
connected (they no longer need the code). To revoke connected workers today,
stop/restart the controller or wait for them to disconnect; there is no
per-worker kick API yet.

There is a deliberate small race: a connection that took its PSK snapshot just
before rotation can still complete with the old code. Rotate when convenient
and rotate again if an old code may have been observed mid-handshake.

## Threat model

### In scope / protected

- **Passive eavesdropping** on a shared LAN: all post-handshake traffic is
  ChaCha20-Poly1305 encrypted with forward-secret Noise session keys. Only IP
  addresses, ports, timing and frame sizes are visible.
- **Active machine-in-the-middle**: Noise `XX` authenticates both static keys
  and the handshake transcript; `psk3` requires the pairing code. A MITM
  cannot complete the handshake with the worker without the code (the worker
  verifies the encrypted acknowledgement) or with the controller without the
  code. A worker pinning the controller fingerprint additionally rejects a
  substituted controller key immediately after message 2, before sending its
  own static key or registration.
- **Replay**: fresh ephemeral keys and monotonically increasing Noise transport
  nonces make replayed handshake or transport frames fail.
- **Unauthenticated jobs**: jobs can only be sent over an authenticated
  encrypted channel. Unpaired machines cannot register, send jobs or inject
  output.
- **Resource exhaustion from untrusted peers (bounded)**: handshake/registration
  deadlines, header-first frame length checks, maximum frame sizes, maximum
  registration/job metadata sizes, per-job output budgets on both ends, worker
  liveness reaping and clean socket shutdown. Oversized or malformed input is
  rejected before large allocations.
- **Accidental secret leakage into jobs**: jobs do not inherit the worker's
  environment; only an explicit allow-list plus controller-provided `env` is
  passed. Jobs run directly without shell interpretation unless the controller
  explicitly chooses a shell.

### Out of scope / not protected

- **Pairing code sharing**: the code is a bearer credential for the LAN. Anyone
  who obtains a currently valid code can pair, choose an unused `worker_id` and
  claim roles/capabilities (the controller accepts any valid registration).
  Share it out of band, rotate it after pairing, and pin the controller
  fingerprint to detect substitution. Rotating the code does not disconnect
  already-paired workers.
- **Authorization granularity**: roles are enforced, but every paired worker is
  otherwise equally trusted to execute controller-supplied jobs. There are no
  per-worker ACLs, audit signatures or job-level permissions yet.
- **Compromised endpoints**: a compromised dashboard or worker process can read
  its own keys, pairing code and job output. Static keys on disk are only
  protected by file permissions (`0600` on Unix when created by
  `load_or_create`); use OS disk encryption/ACLs as appropriate. Private keys
  are redacted from `Debug` output.
- **Traffic metadata**: IP/port, timing, frame lengths (and therefore coarse
  output volume) are observable on the LAN. There is no traffic padding.
- **Denial of service by a LAN attacker**: an attacker can open many TCP
  connections and consume threads/sockets until handshake/registration
  timeouts fire; every accepted connection currently gets a thread. There is
  no connection-rate limiter or global connection cap yet. An attacker who
  knows the pairing code is already authorized.
- **Job sandboxing / OS isolation**: jobs run with the worker OS user's full
  privileges and can read/write files and use the network available to that
  user. The fresh scratch directory is a working-directory/separation measure,
  not a security sandbox. `work_dir` itself is trusted. There are no CPU,
  memory, disk or process-count quotas per job.
- **Process-tree termination**: timeout, cancellation, and completion cleanup
  terminate the job's process group (Unix) or Job Object (Windows), which
  covers descendants that stay in the job's tree. A descendant that
  intentionally detaches (`setsid()` on Unix, breakaway job flags on Windows,
  or a Windows job assignment refusal with only a short-lived `taskkill /T`
  fallback) is not tracked and can still hold stdout/stderr pipes open after
  the direct child exits.
- **Output fidelity**: stdout/stderr are relayed as UTF-8 lossy text chunks, so
  binary output is not preserved byte-for-byte and split multi-byte sequences
  can contain replacement characters. Output beyond the byte budget is dropped
  and only flagged via `output_truncated`.
- **Post-compromise forward secrecy**: Noise `XX` gives forward secrecy for
  session traffic, but static keys are not rotated automatically. A stolen
  controller static private key plus a current pairing code allows
  impersonation. Rotate static keys and pairing codes as needed.
- **Large messages**: authenticated frames are capped at 65,536 bytes by the
  Noise message limit; a job whose JSON exceeds the transport frame limit is
  refused with `FrameTooLarge` rather than fragmented.

## Public API overview

Re-exported at the crate root (`worker_net`):

- **Server**: `Server::start(ServerConfig) -> Result<(Server, Receiver<ServerEvent>)>`,
  `local_addr`, `is_running`, `pairing_code`, `rotate_pairing_code`,
  `fingerprint`, `public_key_hex`, `workers`, `worker`, `dispatch_job`,
  `dispatch_to_idle`, `stop` (plus `Drop`). `ServerConfig { bind_addr,
  identity, handshake_timeout, registration_timeout, heartbeat_interval,
  worker_timeout, write_timeout, max_frame_len, max_job_output_bytes }`,
  `ServerConfig::new`, `ServerConfig::recommended`.
- **Worker**: `run_worker(config, stop)`, `run_worker_observed(config, stop, observer)`,
  `run_worker_session(&config, stop)` (single attempt, no retry),
  `WorkerHandle::{spawn, spawn_with_stop, stop_flag, request_stop, is_finished,
  stop, join}`. `WorkerConfig::new(...)`, `with_identity`,
  `with_pinned_server_key`, and public fields for capabilities/labels/timeouts/
  backoff/`max_output_bytes`/`max_frame_len`. `WorkerEvent`.
- **Crypto and pairing**: `StaticKey`, `ServerIdentity`, `WorkerIdentity`
  (`generate`, `from_private_key_hex`, `load_or_create`, `private_key_hex`,
  `public_key`, `public_key_hex`, `fingerprint`, `fingerprint_hex`),
  `generate_pairing_code`, `try_generate_pairing_code`,
  `normalize_pairing_code`, `is_valid_pairing_code`, `generate_worker_id`,
  `is_valid_pin`, `pin_matches`, `fingerprint_for_public_key`,
  `fingerprint_hex_for_public_key`.
- **Jobs and snapshots**: `JobSpec` (with `new`, `arg`, `args`, `env`,
  `timeout_ms`, `validate`), `JobAssignment`, `JobResult` (`is_success`),
  `WorkerRegistration`, `WorkerRole`, `OutputStream`, `CurrentJob`,
  `WorkerSnapshot`.
- **Events**: `ServerEvent::{WorkerConnected, WorkerUpdated,
  WorkerDisconnected, PairingRejected, RegistrationRejected,
  PairingCodeRotated, JobStarted, JobOutput, JobFinished, JobRejected}` and
  `WorkerEvent::{Connecting, Connected, Disconnected, AttemptFailed,
  ReconnectScheduled}`.
- **Protocol**: `protocol::ClientMessage`, `protocol::ServerMessage` and the
  limit constants `MAX_FRAME_LEN`, `MIN_FRAME_LEN`, `HANDSHAKE_MAX_FRAME_LEN`,
  `MAX_NOISE_MESSAGE_LEN`, `MAX_TRANSPORT_FRAME_LEN`, `MAX_PLAINTEXT_LEN`,
  `NOISE_PATTERN`.
- **Errors**: `Error` (with `is_timeout()`), `Result<T>`.

Server events are emitted in a deterministic order for a job under the
controller's worker-state lock: `JobStarted`, `WorkerUpdated` (busy), zero or
more `JobOutput`, then `JobFinished` (and a final `WorkerUpdated` once idle).
This prevents a fast worker's `JobFinished` from being emitted before
`JobStarted`.

## GPUI / dashboard integration notes

- Create the `Server` once and keep it in app state (it is `Send + Sync`); keep
  the `Receiver<ServerEvent>` in the UI or hand it to a bridge thread that
  forwards events into GPUI's async channel. `std::sync::mpsc::Receiver` is
  single-consumer and is not `Sync`.
- Events are unbounded. Drain them regularly (for example once per UI tick
  with `try_iter()+try_recv`). Job output volume is bounded per job by
  `max_job_output_bytes` (default 4 MiB), but each chunk is a separate event.
  `WorkerUpdated` is emitted on dispatch and finish only, not on every
  heartbeat, so heartbeats do not flood the UI.
- For rendering, `server.workers()` gives an immediately consistent snapshot
  sorted by name and id; `WorkerUpdated`/`JobFinished` carry snapshots too.
- Pairing UX: show `server.pairing_code()` and `server.fingerprint()` together;
  provide a rotate button wired to `rotate_pairing_code()`; show
  `PairingRejected`/`RegistrationRejected` events as connection diagnostics.
- To start a worker embedded in the dashboard process for testing, use
  `WorkerHandle::spawn(config)`. Its `Drop` stops and joins; in a GPUI UI
  callback prefer `request_stop()` and observe `is_finished()` to avoid
  blocking the UI thread while the worker wakes from its poll/connect timeout.
- `server.stop()` is idempotent and also runs on `Drop`; it joins accept,
  monitor and connection threads. With a stalled raw TCP client during
  handshake or registration it returns promptly because active sockets are
  shut down after the stop flag is set.
- `examples/worker_cli.rs` shows argument parsing, persistent worker key,
  optional pin, capabilities/labels and event logging for a CLI worker.

## Testing and development

All tests use loopback `127.0.0.1:0` servers, short timers and stop flags. On
Windows the test commands use `cmd /C ...`; on Unix they use `sh -c ...`.
Timeout tests spawn a direct long-running child (`ping` on Windows, `sleep` on
Unix), and process-tree tests use shell jobs whose descendants inherit the
output pipes to verify that timeout, completion and worker shutdown terminate
the whole tree and still emit `JobFinished` promptly.

PowerShell (Windows):

```powershell
$env:Path = "$env:USERPROFILE\.cargo\bin;$env:Path"
Set-Location tools/dashboard/worker-net
cargo test --target-dir target
cargo check --target-dir target
cargo clippy --all-targets --target-dir target -- -D warnings
```

The crate keeps its own `target/` directory so it never touches the parent
dashboard crate's build artifacts.

Test coverage (41 tests):

- **22 unit tests** (`src/`): pairing code generation/normalization/PSK,
  static key round-trip, persistent identity file, pin matching, handshake
  success/failure/timeout/pin mismatch, wrong PSK clean rejection, oversized
  and invalid handshake frames, corrupt ciphertext, wrong transport frame type,
  empty/oversized transport frames, replay rejection, plaintext size limit,
  worker-side role/busy/empty-program rejection (including an over-the-wire
  fake-controller test), output budget arithmetic, heartbeat ping + reaping of
  an unresponsive registered worker.
- **8 job integration tests** (`tests/job_dispatch.rs`): compile job
  stdout/stderr streaming and cleanup, role matching with multiple workers and
  a both-roles worker, role mismatch dispatch rejection, busy/no-eligible and
  idle recovery, non-zero exit/spawn failure/empty program, timeout kill and
  worker usability, stopping a worker during an active job, fresh scratch dirs
  and sanitized environment, output truncation at controller and worker limits.
- **9 connection integration tests** (`tests/worker_connection.rs`):
  registration fields and pinned fingerprint, heartbeat `last_seen`, wrong
  pairing code rejection, pairing rotation (old rejected, new accepted,
  existing stays connected), pin mismatch, oversized/invalid raw frames and
  continued server health, reconnect/backoff/stop, idempotent stop and
  dispatch-after-stop, prompt stop with the default 5 s heartbeat, invalid
  configurations.
- **2 doc tests** from the crate-level examples.

Dependencies (all pure Rust; no C/OS build tooling): `snow` 0.10 (Noise),
`serde`/`serde_json`, `getrandom` (OS RNG), `blake2` (PSK/fingerprint KDF),
`curve25519-dalek` (public key derivation), `hex`, `thiserror`, plus
target-specific process-containment helpers `rustix` (Unix process groups) and
`win32job` (Windows Job Objects). `snow` is configured with only the
ChaCha20-Poly1305, BLAKE2s, Curve25519 and `getrandom` provider features needed
by the protocol.

## Known limitations and future work

- No per-worker kick/revocation API; rotation only affects new handshakes.
- No connection cap / rate limiting against LAN resource exhaustion.
- No job queue, job cancellation API, or job history store; the dashboard owns
  scheduling and any persistent log of `JobFinished`/`JobOutput` events.
- Descendants that deliberately leave the job's process group / Job Object
  (Unix `setsid()`, Windows breakaway job flags) are not tracked.
- No byte-exact binary output or UTF-8 carry-over across chunk boundaries.
- No automatic static key rotation or pairing-code expiry timer (rotate via
  the API/UI as needed).
- Transport frames are limited to 65,536 bytes by Noise rather than the 1 MiB
  header ceiling; large job specs are rejected instead of fragmented.
- The worker static identity file is only auto-created by callers that use
  `WorkerIdentity::load_or_create`; `WorkerConfig::new` generates an ephemeral
  identity and worker id unless the caller supplies persistent ones.
