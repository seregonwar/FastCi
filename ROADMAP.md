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
  direct-mode manifests for GCC, Clang, MSVC `cl.exe`, `rustc`, `zig`, `swiftc`
  and `esbuild`; link cache for GCC, Clang and MinGW (MSVC `link.exe` is a
  transparent pass-through).
- **Remote CAS and distributed compilation**: `http://`, `https://` and
  `file://` backends plus `fastci remote-serve` with Bearer auth, quota eviction
  and read-only PR mode; `dist-serve`/`dist-worker` with capability matching,
  `FCIA` v1 archives and OS sandboxing.
- **Multi-language dependency scanning**: 10-language SIMD scanner wired into
  `fastci deps` and `scan_deps` jobs.
- **Statcache v5 (`FCS2`)**: exact metadata identity, NTFS USN tracking on
  Windows, per-cache keyed BLAKE3-256 sample MAC, opt-in `fast` and full
  `strict` / `critical_inputs` verification.
- **FFI C ABI v1**: optional shared library (`libfastci_ffi`) with contract
  tests, plus stdlib-only Python (`ctypes`) and zero-dependency Rust bindings.
- **CI verification matrix**: Fil-C (`x86_64`/`aarch64`, `FUGC_VERIFY=1`), Linux
  GCC/Clang with ASan/UBSan, macOS ARM64 with ASan/UBSan, Windows MSVC + MASM64,
  MinGW GCC/Clang, cppcheck, CodeQL, TSan for the distributed scheduler/HTTP
  stack, randomized cache mutation tests, upstream ccache/sccache parity
  scenarios and five libFuzzer smoke targets.
- **Release artifacts**: per-platform CLI + FFI shared-library archives for six
  targets, `SHA256SUMS.txt`, installer checksum verification and continuous
  cross-platform benchmarks on `main`.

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

- [ ] **Freeze and version compatibility contracts** (issue #171): document and test
  compatibility/migration rules for the manifest schema, CAS/action cache
  layout, remote CAS layout, statcache format (`FCS2` v5), distributed `FCIA`
  archives and FFI C ABI v1. Unsupported old formats must be rejected or
  migrated explicitly, never reinterpreted silently.
- [ ] **MSVC `link.exe` link cache** (issue #172): fingerprint the MSVC CRT, import libraries
  and default library set so MSVC link steps can be cached safely rather than
  passed through.
- [ ] **Package registry distribution** (issue #173): publish Python wheels (PyPI), the Rust
  crate (crates.io), Homebrew formula/tap, winget/Scoop manifests and other
  registry packages from the release pipeline, with signed packages and
  install/upgrade documentation.
- [ ] **Platform, sanitizer and fuzzing parity** (issues #174, #175): add or explicitly decide on
  Windows ASan support, macOS `x86_64` and Windows `arm64` target support,
  broaden mutation and upstream-parity runs across all supported toolchains,
  and extend fuzzing beyond the weekly run (longer/soak fuzz runs and expanded
  corpora).
- [ ] **Windows UTF-8 / wide-path support for DLL hosts** (issue #178):
  Windows core file/process/environment APIs currently rely on the ANSI code
  page. Host executables without a UTF-8 `activeCodePage` manifest (for example
  normal Python/Rust processes) cannot reliably pass non-ASCII paths through the
  FFI. Move path/env handling to wide Win32 APIs or explicit UTF-8/UTF-16
  conversions and add Unicode Python/Rust FFI tests on Windows.
- [ ] **Production soak** (issue #176): sustained multi-repository/CI workload runs covering
  cache hit correctness, concurrency, GC and remote-CAS behavior, with
  documented resource/latency limits.
- [ ] **External security review** (issue #176): independent review of parsers, archive
  extraction, HTTP framing, path validation and cache trust boundaries, with all
  high/critical findings resolved or explicitly accepted.
- [ ] **Release readiness**: finalize the v1.0.0 compatibility matrix, migration
  guide, threat-model review and removal of the pre-v1.0.0 warning only after
  the items above are complete.
