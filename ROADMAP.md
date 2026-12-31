# FastCi Roadmap

FastCi is pre-v1.0.0. This roadmap is a factual snapshot of what exists today and
what remains before a v1.0.0 compatibility and stability commitment. It is not a
schedule or a promise of delivery dates; items move only when their tests and
documentation land.

## Current Baseline

Implemented and exercised in CI:

- **DAG runner and local CAS**: critical-path scheduler with `cpu_slots`/`mem_mb`
  accounting, local content-addressable `.slz` archives, hardlink/atomic
  materialization, GC, statistics, JSON reports and Markdown summaries.
- **Compiler and link cache**: `fastci wrap` / `fastci cc` with compiler-exact
  direct-mode manifests (`FCDM` v3, whole-record CRC32C) for GCC, Clang, MSVC
  `cl.exe`, `rustc`, `zig`, `swiftc` and `esbuild`; link cache for GCC, Clang,
  MinGW and MSVC (`link.exe`, `lld-link.exe`, `cl.exe` link mode cached
  fail-closed with CRT/SDK/static-library `.drectve` closure, linker env,
  `-Wl`/`-Xlinker` inputs, thin archives/ld scripts and restored side outputs;
  unmodeled links fall back directly).
- **External dependency scanner hooks**: manifest top-level `hooks` registry
  with job `dep_hook`/`lang` binding and `FASTCI_HOOKS_FILE`/`FASTCI_DEP_HOOK`
  for ccache; shell-free direct execution, sanitized env, timeouts/output caps,
  strict JSON protocol, fail-closed stdout/errors and key contribution of hook
  identity, executable content, dependencies and digest inputs (`docs/hooks.md`).
- **Remote CAS and distributed compilation**: `http://`, `https://` and
  `file://` backends with absolute I/O deadlines and 16 MiB/256 MiB caps plus
  `fastci remote-serve` with Bearer auth, quota eviction and read-only PR mode;
  `dist-serve`/`dist-worker` with capability matching, `FCIA` v1 archives and OS
  sandboxing. Pluggable Redis RESP2 and S3-compatible gateway adapters are
  pending merge (see below).
- **Local cache operations and reporting**: local CAS quarantine/self-heal
  (`<cache>/quarantine`, GC/stats reporting, `cache clear` cleanup), `fastci
  report` (hit/miss, per-tool, heaviest entries, near-hits), `fastci metrics`
  (Prometheus 0.0.4 and OTLP JSON), and read-only `fastci init --json`
  workspace discovery/cacheability/impact analysis (pending merge).
- **Multi-language dependency scanning**: 10-language SIMD scanner wired into
  `fastci deps` and `scan_deps` jobs, with newly closed language-form gaps and
  opaque dependency fail-closed handling.
- **Statcache v5 (`FCS2`)**: exact metadata identity, NTFS USN tracking on
  Windows, per-cache keyed BLAKE3-256 sample MAC, strict framing/CRC validation,
  opt-in `fast` and full `strict` / `critical_inputs` verification.
- **FFI C ABI v1**: optional shared library (`libfastci_ffi`) with contract
  tests, plus stdlib-only Python (`ctypes`) and zero-dependency Rust bindings.
- **CI verification matrix**: Fil-C (`x86_64`/`aarch64`, `FUGC_VERIFY=1`), Linux
  GCC/Clang with ASan/UBSan, macOS ARM64 with ASan/UBSan, Windows MSVC + MASM64,
  MinGW GCC/Clang, cppcheck, CodeQL, TSan for the distributed scheduler/HTTP
  stack, randomized cache mutation tests, upstream ccache/sccache parity
  scenarios and five libFuzzer smoke targets (with `FASTCI_FUZZ` instrumenting
  `slz` and `fastci_sjson`); POSIX symlink/TOCTOU and Windows Unicode/wide-path
  regressions are covered.
- **Release artifacts**: per-platform CLI + FFI shared-library archives for six
  targets, `SHA256SUMS.txt`, SPDX SBOM, GitHub attestations, Python wheel and
  Rust crate, hardened installers/action source builds, change-gated daily
  nightly prereleases (`vX.Y.Z-nightly.<date>.<run>`) and continuous
  cross-platform benchmarks on `main`.

## Pending Merge (in review)

- **`feat/v1-contracts` (issue #171)**: `docs/CONTRACTS.md` freezes v1
  contracts for manifest, FCDM v3, FCS2 v5, CAS schema 1, Remote CAS protocol
  v1, FCIA v1 and FFI ABI v1, with strict manifest version/size, statcache
  flags/NUL framing, CAS metadata schema validation and mismatch tests.
- **`feat/init-discovery` (issue #219)**: `fastci init` workspace auto-discovery
  (CMake, Make, Meson, Ninja, Cargo, Go, Zig, Python, `package.json` scripts,
  Maven, Gradle, .NET, Swift, Xcode), per-step cacheability reasons and
  deterministic heuristic impact estimate; `--json` read-only analysis.
- **`feat/remote-backends` (issue #221)**: pluggable Redis RESP2
  (`redis://...`, plaintext only, `rediss://` rejected) and S3-compatible
  gateway (`s3://bucket[/prefix]?endpoint=...&region=...`, path-style, Bearer
  token, no SigV4) backends, `FASTCI_REMOTE_URL` alias and env fallbacks
  (`FASTCI_REDIS_USERNAME`/`PASSWORD`, `FASTCI_S3_ENDPOINT`).
- **`fix/path-dotdot-false-positives` (issue #231)**: segment-aware parent-ref
  checks replace substring `..` false positives across path validation.
- **`fix/walk-files-errors` (issue #232)**: `fci_walk_files_strict()` and strict
  cache-key/dependency/archive/restore callers propagate directory errors
  instead of silently truncating lists.

## v0.5.0 Additions

- FFI hardening and Python/Rust bindings (merged on `main`).
- Release supply chain: SPDX SBOM and GitHub artifact attestations alongside
  `SHA256SUMS.txt`, plus Python wheel and Rust crate release assets.
- Continuous fuzzing: weekly scheduled (and manually dispatchable) libFuzzer
  workflow with a persisted corpus and crash artifact upload, complementing the
  CI smoke pass.
- Documentation consistency: Statcache v5 (`FCS2`) references, accurate security
  and supply-chain documentation, and this roadmap.

## v1.0.0 Readiness Checklist

- [x] **Freeze and version compatibility contracts** (issue #171): `docs/CONTRACTS.md`
  freezes compatibility/migration rules for the pipeline manifest, FCDM v3
  direct-mode manifests, CAS schema 1, remote CAS protocol/layout, statcache
  (`FCS2` v5), distributed `FCIA` v1 archives and FFI C ABI v1. Strict
  manifest version/size, statcache flags/NUL framing, CAS metadata schema
  validation and mismatch tests are on `feat/v1-contracts` (pending merge);
  unsupported/old formats are rejected or treated as clean misses, never
  reinterpreted silently.
- [x] **MSVC `link.exe` link cache** (issue #172): merged on `main`; safe
  `link.exe`/`lld-link.exe`/`cl.exe` link-mode steps are cached fail-closed with
  `.drectve` `/DEFAULTLIB` closure over CRT/SDK/static libraries, toolchain and
  linker environment fingerprints, and restored import-library/PDB/manifest
  side outputs. Unmodeled/ambiguous links remain direct pass-throughs.
- [ ] **Package registry distribution** (issue #173): publish Python wheels (PyPI), the Rust
  crate (crates.io), Homebrew formula/tap, winget/Scoop manifests and other
  registry packages from the release pipeline, with signed packages and
  install/upgrade documentation. (Release archives, wheel/crate assets and
  nightly prereleases exist; registry publication is not done yet.)
- [ ] **Platform, sanitizer and fuzzing parity** (issues #174, #175): add or explicitly decide on
  Windows ASan support, macOS `x86_64` and Windows `arm64` target support,
  broaden mutation and upstream-parity runs across all supported toolchains,
  and extend fuzzing beyond the weekly run (longer/soak fuzz runs and expanded
  corpora).
- [x] **Windows UTF-8 / wide-path support for DLL hosts** (issue #178):
  core file/process/environment APIs convert UTF-8 to UTF-16 at the Win32
  boundary and call wide APIs, so host executables without a UTF-8
  `activeCodePage` manifest (normal Python/Rust processes) handle non-ASCII
  paths through the FFI. Covered by Unicode Python/Rust FFI tests on Windows
  and mutation category `wide_fs_paths`.
- [ ] **Production soak** (issue #176): sustained multi-repository/CI workload runs covering
  cache hit correctness, concurrency, GC and remote-CAS behavior, with
  documented resource/latency limits. Short stress/concurrency tests exist
  (CAS/GC/remote/quarantine and scheduler), but a long-running production soak
  is not done yet.
- [ ] **External security review** (issue #176): independent review of parsers, archive
  extraction, HTTP framing, path validation and cache trust boundaries, with all
  high/critical findings resolved or explicitly accepted.
- [ ] **Release readiness**: finalize the v1.0.0 compatibility matrix, migration
  guide, threat-model review and removal of the pre-v1.0.0 warning only after
  the items above are complete.
