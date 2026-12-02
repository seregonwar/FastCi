# Distributed compilation

Status: design + phased implementation plan. The existing Remote CAS remains the
artifact transport; this document adds remote execution (scheduler + workers).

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

All endpoints require `Authorization: Bearer <token>`.

| Method | Path | Purpose |
|---|---|---|
| POST | `/dist/register` | worker id, capabilities, slots |
| POST | `/dist/jobs` | submit job, returns `{id}` |
| GET | `/dist/jobs/next?worker_id=…` | long-poll (≤25 s), 204 if none |
| POST | `/dist/jobs/<id>/result` | status, object key, exit, stdout/stderr |
| GET | `/dist/jobs/<id>` | client poll: pending/running/done/error |

Scheduler state:

- `pending` → `running` (assigned to a matching worker) → `done|error`.
- Job timeout and worker heartbeat TTL mark jobs failed; clients fall back.
- Queue and result buffers are bounded (jobs, input/output bytes, TTL).
- Workers never receive a job for a capability they did not register.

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

1. **Protocol + scheduler + worker + preprocessed C/C++**
   - In-process scheduler/worker unit tests and loopback end-to-end test.
   - Hit path unchanged; distributed miss returns a byte-correct object (linked
     and executed); fallback tests for wrong token, no worker, timeout and
     compiler mismatch.
   - Concurrency: N clients × M workers, no job duplication.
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
