# Distributed compilation

Status: scheduler core, authenticated HTTP service, worker and `fastci cc`
client hook implemented on `feat/distributed-scheduler`. Distributed
compilation is opt-in via environment/flags; without them the normal cache and
compile path is unchanged.

## Goals

- Offload C/C++ translation units to remote workers when a local compile misses.
- Keep the local cache key and fallback semantics unchanged: a distributed
  failure or rejection always falls back to the local compiler.
- Authenticate clients and workers; cap request/artifact sizes and timeouts.
- Match workers by capability (OS, architecture, compiler identity, features).
- Reuse the Remote CAS for input/output transfer and integrity checks.
- Never let a worker write outside its isolated job directory.

## Non-goals for phase 1

- Rust/Cargo and MSVC distributed compilation (phase 2+).
- Distributed linking (the existing link cache stays local/server-side).
- Multi-tenant sandboxing (phase 3 adds bubblewrap/Windows job objects).
- Precompiled headers, modules, debug info, LTO and side outputs (fallback local).

## Roles

```text
fastci cc ──submit/poll──> scheduler ──assign──> worker
     │                        │                     │
     └──── Remote CAS <───────┴──── Remote CAS <────┘
           (inputs)                 (outputs)
```

- **Client**: computes the local cache key. On a distributable miss, preprocesses
  the TU locally, uploads the preprocessed source as a CAS blob, submits a job
  and polls for the result. On success writes the returned object and lets the
  normal cache-store path run; on any error runs the compiler locally.
- **Scheduler**: authenticated HTTP service with an in-memory job queue,
  worker registry and capability matching. It does not compile.
- **Worker**: registers capabilities and slots, long-polls for jobs, fetches the
  input blob, compiles in a fresh temp directory, uploads the object blob and
  reports exit/stdout/stderr.

## Capabilities and job

Capability string (phase 1):
`os/arch/compiler_id`, where `compiler_id` is BLAKE3 of the compiler basename and
the normalized `--version` output. The client and worker must match exactly.
Toolchain contents are trusted; a mismatch rejects the job and the client falls
back locally.

Job fields (JSON, phase 1):

```json
{
  "compiler": "gcc",
  "compiler_id": "…",
  "os": "linux",
  "arch": "x86_64",
  "mode": "c",
  "args": ["-O2", "-fPIC", "-Wall"],
  "source_key": "<blake3>",
  "timeout_ms": 120000
}
```

`source_key` points to a CAS blob containing the preprocessed source. The worker
compiles with:

```text
<worker-cc> <args> -x <cpp-output|c++-cpp-output> -c <job>/input.i -o <job>/out.o
```

Only code-generation flags are forwarded; preprocessing/include/dependency flags
stay on the client. The client keeps the original depfile (generated while
preprocessing) and the normal output keys.

## Protocol (HTTP/1.1, bearer token)

All endpoints except `GET /healthz` require `Authorization: Bearer <token>`.
The service is implemented by `fci_dist_service_serve` over the bounded
transport in `src/dist/dist_http.c`. Connections are short-lived: one request
per connection, `Connection: close`, strict Content-Length framing, no chunked
transfer encoding. This removes request-smuggling state at the cost of a new
TCP connection per poll; phase 1 workers poll with a short sleep and a future
revision can add keep-alive behind the same handler.

| Method | Path | Purpose |
|---|---|---|
| GET | `/healthz` | liveness, no auth |
| POST | `/dist/register` | worker id, capabilities, slots |
| POST | `/dist/jobs` | submit job, returns `{job_id}` |
| GET | `/dist/jobs/next?worker_id=…` | claim one matching job, `204` if none |
| POST | `/dist/heartbeat` | refresh a worker lease while compiling |
| POST | `/dist/jobs/<id>/result` | success (`object_key`, `exit_code: 0`) or failure (`error` / non-zero exit) |
| GET | `/dist/jobs/<id>` | client poll: pending/running/done/failed/expired |

Submit body:

```json
{
  "os": "linux", "arch": "x86_64", "compiler_id": "<blake3>",
  "request_key": "<blake3>", "input_key": "<blake3>",
  "lang": "c",
  "args": ["-O2", "-fPIC"],
  "timeout_ms": 120000
}
```

`lang` is `c` or `c++`; `args` contains only forwarded code-generation flags.
The scheduler recomputes `request_key` from capability, language, preprocessed
input and args, and rejects a mismatch. Workers re-validate every forwarded flag
against a denylist (output/preprocessing/plugin/response-file/side-output
flags) before invoking the configured compiler.

The idempotency check is strict: reusing `request_key` with a different
capability or `input_key` is rejected instead of returning the existing job.
A matching retry returns the same `job_id`, including for completed jobs until
their TTL expires.

Scheduler state:

- `pending` → `running` (assigned to a matching worker) → `done|failed|expired`.
- Job timeout and worker heartbeat TTL mark jobs failed; clients fall back.
- Queue and result buffers are bounded (jobs, input/output bytes, TTL).
- Workers never receive a job for a capability they did not register.
- A result is accepted only from the worker that owns a running job, before the
  job deadline; duplicate, late and wrong-worker results are rejected.

HTTP limits: 32 KiB request head, 256 KiB service JSON body, 1 MiB transport
body, 64 headers, 4096 jobs, 256 workers, 5 s absolute request deadline. The
scheduler reaper runs every 250 ms by default. Tokens are compared in constant
time; token bytes are restricted to visible ASCII.

Implementation and tests:

- `src/dist/dist_sched.c` — transport-independent state machine (capability
  matching, slots, leases, idempotency, deadlines, expiry).
- `src/dist/dist_http.c` — strict bounded HTTP/1.1 server and client with
  short-lived connections, absolute read deadlines and non-blocking connect.
- `src/dist/dist_service.c` - authenticated JSON adapter over the scheduler.
- `src/dist/dist_worker.c` - worker: registration/heartbeat, CAS input fetch
  and verification, isolated job directory, compiler run, checked object push
  and result reporting.
- `src/dist/dist_client.c` - `fastci cc` miss path: local preprocessing, input
  upload, scheduler submit/poll, CAS fetch, BLAKE3 verification and atomic
  object install; every failure returns to the local compiler.
- `tests/test_dist.c` — deterministic and randomized state-machine tests.
- `tests/test_dist_http.c` — loopback tests: token/auth, malformed bodies,
  idempotency conflicts, wrong-worker/duplicate/late results, worker loss,
  job expiry, and concurrent submitters/workers.
- `tests/test_dist_worker.c` — end-to-end worker and client with a fake compiler
  and file Remote CAS: object transfer, compile failure, timeout, missing input,
  unsafe args, two-slot concurrency, client fallback and the real ccache miss
  hook (including a subsequent local cache hit).
- `fuzz/fuzz_dist_http.c` — libFuzzer harness for the request-head parser.
- Sanitizer gates: ASan/UBSan and TSan are clean locally for all three test
  binaries (WSL needs `setarch "$(uname -m)" -R` for ASan/TSan).

## Client enablement

```bash
export FASTCI_DIST_URL=http://scheduler:8981
export FASTCI_DIST_TOKEN=<shared-secret>
export FASTCI_DIST_CAS_URL=http://cas:8980     # or file:///shared/cas
export FASTCI_DIST_CAS_TOKEN=<cas-secret>     # optional
export FASTCI_DIST_TIMEOUT_MS=30000           # total fallback budget
# optional, when client/worker compiler basenames differ:
export FASTCI_DIST_COMPILER_ID=<blake3>

fastci dist-serve --port 8981 --token "$FASTCI_DIST_TOKEN"
fastci dist-worker --scheduler "$FASTCI_DIST_URL" --token "$FASTCI_DIST_TOKEN" \
  --cas "$FASTCI_DIST_CAS_URL" --id worker-1 --cc /usr/bin/gcc --slots 4
```

`fastci cc --dist-url ... --dist-token ... --dist-cas ...` overrides the
environment. The client checks `/healthz` for a registered worker before doing
preprocessing/upload, so a scheduler with no workers falls back immediately.
The object is stored back in the local/remote cache under the normal action key,
so the next invocation is an ordinary hit. Remote stdout/stderr capture is not
part of phase 1; a successful remote compile installs an empty replay log, and a
remote failure falls back to the local compiler with its real diagnostics.

## Transport and integrity

- Input: preprocessed source is written to a temporary CAS blob; the client
  pushes it with the existing `fci_remote_cas_push_blob`; `source_key` is the
  BLAKE3 digest.
- Output: the worker writes the object to its job CAS and pushes it with the
  same API; the result reports `object_key`.
- The client verifies the downloaded object with BLAKE3 before installing it,
  and only then stores it in the compiler cache.
- Large artifacts never travel in JSON; scheduler messages stay small.

## Cache correctness

- The local compiler cache key is computed exactly as today, before the job is
  submitted. The worker is an execution backend, not a second cache authority.
- Distributed mode is attempted only when the invocation is already cacheable
  and the following are absent: debug info, depfile/MJ, PCH/modules, LTO,
  assembler sources, time macros, plugins/specs and other unmodeled inputs.
- The returned object is installed only after BLAKE3 verification; otherwise the
  client recompiles locally.
- A distributed compile that fails (worker error, timeout, crash, mismatch,
  network) is indistinguishable from a local miss for correctness: local
  fallback runs the same command.

## Security

- Bearer token shared by scheduler, workers and clients; rotate per project.
- Worker/compiler allowlist is configured by the scheduler deployment; the
  client cannot request an arbitrary executable.
- Job directory is fresh per job and deleted after the result; no output path
  from the client is used on the worker.
- Phase 1 trusts the LAN and toolchain; phase 3 adds OS sandboxing:
  bubblewrap/chroot on Linux, Job Objects + restricted token on Windows.
- Limits: max preprocessed bytes, max object bytes, max args, max jobs per
  worker, compile timeout, queue TTL, HTTP body cap.

## Phases and acceptance

1. **Protocol + scheduler + worker + preprocessed C/C++** (implemented)
   - Scheduler/service/worker/client unit and loopback end-to-end tests.
   - Hit path unchanged; distributed miss returns a verified object (real GCC
     link+run smoke test); fallback tests for wrong token, no worker, timeout,
     compile failure and compiler mismatch.
   - Concurrency: concurrent clients/workers, no job duplication.
   - Not yet: remote stdout/stderr replay, depfile/MJ jobs (fallback local),
     sandboxing and toolchain packaging.
2. **CAS archive transport + MSVC/Rust**
   - Full input tree for source/depfile modes; MSVC `/E` and Rust `rustc` jobs.
   - Toolchain packaging/capability fingerprints.
3. **Sandbox + observability**
   - OS isolation, per-worker metrics, scheduler persistence/restart, quotas.

## Open questions

- Capability trust: phase 1 hashes compiler version, not the whole toolchain.
  Phase 2 should package/hash the toolchain or use container image digests.
- Scheduler HA/persistence: phase 1 is in-memory; a restart fails pending jobs
  and clients fall back locally.
- Windows worker sandbox: restricted token + job object vs container.
