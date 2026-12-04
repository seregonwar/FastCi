# Distributed compilation

Status: phases 1, 2, and 3 implemented on `main` (scheduler core, authenticated
HTTP service, CAS input-tree archive transport, GCC/Clang/MSVC/Rust workers and
`fastci cc` client hook, OS sandboxing, scheduler observability/quotas, and
atomic state persistence). Distributed compilation is opt-in via environment or
flags; without them the normal cache and compile path is unchanged.

## Goals

- Offload C, C++, MSVC (`cl` / `clang-cl`), and Rust (`rustc`) compilation
  units to remote workers when a local compile misses.
- Support both preprocessed-source transport (`preproc`) and deterministic
  CAS input-tree archives (`archive`, `FCIA` v1) discovered by the transitive
  dependency scanner.
- Keep the local cache key and fallback semantics unchanged: a distributed
  failure or rejection always falls back to the local compiler.
- Authenticate clients and workers; cap request/artifact sizes, queue quotas,
  and timeouts.
- Match workers by capability (`os/arch/compiler_id`) with optional toolchain
  tags and compiler binary digests.
- Isolate worker executions with Linux bubblewrap (`bwrap`), POSIX `setrlimit` /
  `PR_SET_NO_NEW_PRIVS`, or Windows Job Objects, and never let a worker write
  outside its isolated job directory.

## Non-goals

- Distributed linking (the existing link cache stays local/server-side).
- Precompiled headers, C++20 modules, debug info, LTO, and side outputs
  (fall back locally).

## Roles

```text
fastci cc ──submit/poll──> scheduler ──assign──> worker
     │                        │                     │
     └──── Remote CAS <───────┴──── Remote CAS <────┘
        (preproc / FCIA)            (outputs)
```

- **Client**: computes the local cache key. On a distributable miss, either
  preprocesses the TU locally (`-E` or MSVC `/E`) or packs the workspace-local
  dependency tree into a deterministic `FCIA` archive (mandatory for `rust`,
  opt-in for C/C++/MSVC via `FASTCI_DIST_ARCHIVE=1`). Uploads the blob to
  Remote CAS, submits a job, polls for the result, verifies the output BLAKE3
  digest, writes the object atomically, and lets the normal cache-store path
  run. On any error runs the compiler locally.
- **Scheduler**: authenticated HTTP service with a bounded job queue, worker
  registry, capability matching, queue/worker quotas (HTTP `429`), JSON/Prometheus
  telemetry (`/dist/stats`, `/dist/metrics`), and optional atomic JSON state
  persistence (`--state-file`). It does not compile.
- **Worker**: registers capabilities and slots, polls for jobs, fetches and
  verifies the input blob, scans inputs and arguments against strict
  per-language allowlists, executes the configured compiler inside a sandboxed
  per-job scratch directory, uploads the object blob, and reports exit/result.

## Capabilities and job

Capability tuple: `os/arch/compiler_id`.

- Default `compiler_id`: BLAKE3 of compiler basename + normalized version output
  (`--version` for GCC/Clang, `-vV` for `rustc`, or the MSVC `cl` banner).
- Extended fingerprint (`fci_dist_toolchain_id`): optionally folds in an
  explicit `--toolchain-tag` / `FASTCI_DIST_TOOLCHAIN_TAG` (e.g. sysroot or
  container image digest) and/or `--toolchain-hash` /
  `FASTCI_DIST_TOOLCHAIN_HASH=1` (BLAKE3 of the compiler binary itself).
- Client and worker capabilities must match exactly; mismatches fall back locally.

Supported `lang` values: `c`, `c++`, `msvc-c`, `msvc-c++`, `rust`.
Supported `input_mode` values: `preproc` (default when omitted), `archive`
(requires canonical workspace-relative `entry_path`).

Submit body:

```json
{
  "os": "linux", "arch": "x86_64", "compiler_id": "<blake3>",
  "request_key": "<blake3>", "input_key": "<blake3>",
  "lang": "c",
  "input_mode": "archive",
  "entry_path": "src/main.c",
  "args": ["-O2", "-Iinclude", "-DFOO=1"],
  "timeout_ms": 120000
}
```

`request_key` is computed deterministically over capability, `lang`,
`input_mode`, `entry_path` (when `archive`), `input_key`, and forwarded `args`
(`fci_dist_request_key_v3`, identical to v1/v2 for `preproc` mode).

## Protocol (HTTP/1.1, bearer token)

All endpoints except `GET /healthz` require `Authorization: Bearer <token>`.
Connections use short-lived HTTP/1.1 (`Connection: close`), strict
`Content-Length` framing, and no chunked transfer encoding.

| Method | Path | Purpose |
|---|---|---|
| GET | `/healthz` | liveness + worker/job counts, no auth |
| POST | `/dist/register` | worker id, capabilities, slots (429 if slot quota exceeded) |
| POST | `/dist/jobs` | submit job, returns `{job_id}` (429 if pending quota exceeded) |
| GET | `/dist/jobs/next?worker_id=…` | claim one matching job, `204` if none (respects running/per-worker quotas) |
| POST | `/dist/heartbeat` | refresh a worker lease while compiling |
| POST | `/dist/jobs/<id>/result` | success (`object_key`, `exit_code: 0`) or failure (`error` / non-zero exit) |
| GET | `/dist/jobs/<id>` | client poll: pending/running/done/failed/expired |
| GET | `/dist/stats` | JSON snapshot of live queue gauges, cumulative counters, and per-worker telemetry |
| GET | `/dist/metrics` | Prometheus text exposition (`text/plain; version=0.0.4; charset=utf-8`) |

Scheduler state and persistence:

- `pending` → `running` (assigned to a matching worker) → `done|failed|expired`.
- Strict idempotency: reusing `request_key` with mismatched capability,
  `input_key`, `lang`, `input_mode`, or `entry_path` is rejected (`409`).
- When `--state-file` is configured, the scheduler loads prior state on startup,
  re-queues any previously `running` jobs back to `pending` (so restarting the
  scheduler recovers in-flight work cleanly), periodically snapshots via
  `fci_write_file_atomic`, and writes a final snapshot on clean shutdown.

## Worker sandboxing and defense in depth

Workers never accept client-chosen executables or output paths, and apply
multiple layers of isolation before invoking the compiler:

- **Argument allowlist** (`fci_dist_worker_arg_safe_ex`): strict per-language
  flag validation (`c`/`c++`, `msvc-c`/`msvc-c++`, `rust`). Relative `-I`/`/I`,
  `-D`/`/D`, and `-U`/`/U` are allowed only in `archive` mode and never allow
  `..`, absolute paths, or drive letters.
- **Archive integrity & source scan** (`dist_archive` + `fci_dist_worker_archive_source_safe`):
  `FCIA` v1 archives enforce strict canonical sorted relative paths (no `..`,
  no absolute paths, no symlinks, bounded file count and total bytes) and are
  scanned in memory before unpacking to reject escaping `#include`, `#embed`,
  `#include_next`, forbidden inline-asm file/macro directives, and Rust
  `include!` / `include_str!` / `include_bytes!` / `#[path = ...]` / `global_asm!`.
- **OS sandbox** (`--sandbox auto|off|rlimit|bwrap`):
  - **Linux**: `auto` probes bubblewrap (`bwrap`) and, when available, runs the
    compiler inside `--ro-bind / / --dev /dev --proc /proc --tmpfs /tmp`
    with `--unshare-net --die-with-parent --new-session` and only the job
    scratch directory mounted writable at `/work`. When `bwrap` is unavailable
    (or `--sandbox rlimit`), applies `PR_SET_NO_NEW_PRIVS` and POSIX `setrlimit`
    (`RLIMIT_CPU`, `RLIMIT_FSIZE`, `RLIMIT_CORE=0`, opt-in `RLIMIT_AS` via
    `--sandbox-mem-mb`).
  - **macOS / other POSIX**: `setrlimit` (`RLIMIT_CPU`, `RLIMIT_FSIZE`,
    `RLIMIT_CORE=0`, opt-in `--sandbox-mem-mb`).
  - **Windows**: Job Object with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`,
    `JOB_OBJECT_LIMIT_ACTIVE_PROCESS` (`--sandbox-max-procs`, default 64),
    UI restrictions, and opt-in `JOB_OBJECT_LIMIT_JOB_MEMORY` (`--sandbox-mem-mb`).

## Client and service usage

```bash
export FASTCI_DIST_URL=http://scheduler:8981
export FASTCI_DIST_TOKEN=<shared-secret>
export FASTCI_DIST_CAS_URL=http://cas:8980     # or file:///shared/cas
export FASTCI_DIST_CAS_TOKEN=<cas-secret>     # optional
export FASTCI_DIST_TIMEOUT_MS=30000           # total fallback budget
export FASTCI_DIST_ARCHIVE=1                  # optional: archive mode for C/C++/MSVC (always on for rustc)
export FASTCI_DIST_TOOLCHAIN_TAG=ubuntu24-v1  # optional: extra capability tag
export FASTCI_DIST_TOOLCHAIN_HASH=1           # optional: include compiler binary BLAKE3
# optional explicit override:
export FASTCI_DIST_COMPILER_ID=<blake3>

fastci dist-serve --port 8981 \
  --state-file /var/lib/fastci/sched-state.json \
  --max-pending-jobs 1024 --max-running-jobs 256 --max-jobs-per-worker 16

fastci dist-worker --scheduler "$FASTCI_DIST_URL" \
  --cas "$FASTCI_DIST_CAS_URL" --id worker-1 --cc /usr/bin/gcc --slots 4 \
  --sandbox auto --toolchain-tag ubuntu24-v1 --toolchain-hash
```

Prefer `FASTCI_DIST_TOKEN` / `FASTCI_DIST_CAS_TOKEN` environment variables so secrets are not exposed in `ps` output. CLI flags (`--dist-url`, `--dist-cas`, and fallback `--dist-token`) override the environment. The client checks `/healthz` for a registered worker before doing
preprocessing or archive packing, so a scheduler with no workers falls back
immediately.

## Implementation and tests

- `src/dist/dist_archive.c` — deterministic `FCIA` v1 input-tree archive
  packer, traversal/symlink-safe unpacker, and in-memory visitor.
- `src/dist/dist_sched.c` — transport-independent state machine (capability
  matching, slots, leases, idempotency, deadlines, expiry, quotas, stats,
  atomic JSON persistence).
- `src/dist/dist_http.c` — strict bounded HTTP/1.1 server and client.
- `src/dist/dist_service.c` — authenticated JSON & Prometheus adapter over the
  scheduler with startup load, periodic reaper save, and clean shutdown save.
- `src/dist/dist_worker.c` — worker: registration/heartbeat, CAS fetch/verify,
  multi-language archive/preproc execution, sandbox wiring, checked object push.
- `src/dist/dist_client.c` — `fastci cc` miss path for GCC/Clang, MSVC, and
  Rust in both `preproc` and `archive` modes with transparent local fallback.
- `tests/test_dist.c`, `tests/test_dist_http.c`, `tests/test_dist_worker.c` —
  unit, concurrency, archive, quota, persistence, sandbox, MSVC, and Rust
  end-to-end tests.
- `fuzz/fuzz_dist_http.c` — libFuzzer harness for the request-head parser.

