# Changelog

All notable changes to **FastCi** are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- Native Rust + GPUI desktop dashboard (`tools/dashboard`, see `docs/dashboard.md`): replace the Python/local-web dashboard with a local desktop app that switches between the GitHub accounts stored in `gh`, browses projects and Actions runs, and shows the estimated time FastCi saved in each run. `action.yml` prints `fastci stats --json` before the build so single-run savings can be told apart from totals restored with the cache; the app keeps `gh` account isolation strict, adds keyboard shortcuts, live durations, retry/error panels, copy actions, a custom theme, the FastCi icon and executable metadata, and shows each account's GitHub avatar (falling back to initials offline).
- Secure private-LAN worker Fleet (`tools/dashboard/worker-net`): pair remote machines (for example a Mac compile host and a separate release publisher) from the dashboard over an encrypted Noise `XXpsk3_25519_ChaChaPoly_BLAKE2s` channel with a 128-bit pairing code and optional pinned controller fingerprint. Workers connect outbound, expose Compile and Publish roles, run jobs without a shell in fresh scratch directories with sanitized environments, timeouts and output caps, and stream live output to the Fleet job inspector. The Fleet view is organized into Workers/Jobs tabs with a compact server bar and collapsible pairing/activity panels. The legacy Python/JS/HTML dashboard and its tests were removed.

### Fixed
- Manifest variable expansion is now bounded (4 MiB per string, 64 MiB total per parse) instead of allowing small manifests to amplify to tens of GiB; concurrent output-overlap validation now canonicalizes relative outputs (`out/./x`, `out//x`, trailing separators) and uses sorted entries with DAG reachability instead of quadratic pairwise scans, preventing output races and parse CPU DoS. Added manifest validation regression tests.
- Direct-mode include manifests now use FCDM v3 with CRC32C covering the complete record (magic, version, counts, combined dependency digest, sample key and payload) instead of only bytes from the sample key onward. Previously corruption of `combined_digest` or counts passed validation and could select the wrong cached object or misparse entries. The statcache `FCS2` loader now rejects truncated records, wrong record counts and trailing garbage instead of partially loading a table. Added regression tests for malformed statcache framing and manifest header corruption.
- Multi-language dependency scanning now tracks valid import/embed forms that previously left `scan_deps` digests unchanged and could restore stale pipeline outputs: Go `//go:embed` directory trees (including the `all:` prefix), multi-pattern/quoted embeds and same-line `import (...)` blocks (wildcard/computed embed patterns are treated as opaque/uncacheable); Zig multiline/trailing-comma `@import`/`@embedFile` and computed operands (opaque); Python semicolon-separated statements, inline compound-statement suites (`if x: import y`) and `#` inside string literals; Java/Kotlin wildcard package imports, static wildcard imports, nested/member imports and multiple imports on one line; Swift attributed (`@testable`, `@_exported`), access-modified (`public`, `private`, ...) and kind-qualified (`import struct Module.Type`) imports; JS/TS multiple static imports per line, comments between `import`/`export`/`from`/specifier, and TypeScript NodeNext `.js`/`.jsx`/`.mjs`/`.cjs` specifiers mapped to `.ts`/`.tsx`/`.mts`/`.cts` sources; C# `using Alias = Ns.Type;` aliases and multiple using directives on one line.
- Added `fci_dep_scan_result_t.has_opaque_dep`: when a language scanner encounters a dependency form it cannot resolve statically, pipeline scheduling and compiler-cache paths now run the job/command uncached instead of hashing a partial graph. Added mutation-engine category `dep_scan` (Go embedded directory mutation) and regression test `test_dep_scanner_language_forms`.
- Link cache now follows GNU ld script inputs (`GROUP`, `INPUT`, `AS_NEEDED`, `STARTUP`, `INCLUDE`) for explicit files, helper libraries resolved via `-L`/`-l` and implicit driver libraries, hashing quoted/relative/bare referenced files and `-l` references through the linker search paths. Previously relative archive names such as `GROUP ( libfoo.a )` were skipped while the script stayed unchanged, so updating `libfoo.a` could reuse a stale cached executable. Unresolved references make the link uncacheable instead. Added regression test `test_link_cache_ld_script` and mutation category `link_script`.
- Link cache now hashes the external object members of GNU/LLVM thin archives (`!<thin>\n`) for explicit archive inputs, `-L`/`-l` libraries and implicit driver libraries, including long names, directory-relative/absolute paths and nested archive/script members. Previously only the thin archive header was hashed, so rebuilding a member in place left the link key unchanged and returned a stale executable. Added regression test `test_link_cache_thin_archive` and mutation category `link_thin_archive`.
- Distributed compilation archive mode now rejects Rust sources with compile-time environment reads (`env!`/`option_env!`, literal or computed) and other opaque dependencies instead of sending them to a worker whose sanitized environment differs from the client's; the worker also rejects compiled-in env reads as defense in depth. Previously a worker could embed its own `HOME`/environment values and return a wrong object cached under the client's key. Added dist client/worker regressions and mutation category `rust_option_env`.
- Distributed scheduler now grants a freshly dispatched job its full `timeout_ms` execution budget instead of counting time spent queued against it; pending jobs still expire at their submission deadline as the bounded queue-retention deadline. Previously a job that waited most of its timeout in the queue could be dispatched and expire milliseconds later under worker/load latency, causing the `dist_worker` flaky timeouts. Added deterministic scheduler regression, two-wave queue stress test, timeout diagnostics in `test_dist_worker`, and mutation category `dist_sched_budget`.
- Windows child process spawning now converts UTF-8 executable paths, arguments, working directories and environment overrides to UTF-16 and uses `CreateProcessW`; `fci_getcwd`, `fci_getenv`, environment snapshots and child PATH resolution use wide Win32 APIs too. FFI hosts whose active code page is not UTF-8 (e.g. Python on ACP 1252) can now launch Unicode-path executables/arguments and pass Unicode env/cwd values. Added `test_unicode_child_executable_and_args` to the Python FFI suite.
- Windows filesystem, cache, statcache, hashing and remote-file operations now convert UTF-8 paths to UTF-16 at the Win32 boundary and use wide APIs (`CreateFileW`, `GetFileAttributesExW`/`GetFileAttributesW`, `FindFirstFileW`, `CreateDirectoryW`, `CopyFileW`, `CreateHardLinkW`, `MoveFileExW`, `DeleteFileW`, `RemoveDirectoryW`, `_wfopen`/`_wsopen_s`) through shared path helpers. Previously FFI hosts with a non-UTF-8 active code page (e.g. Python/Rust on ACP 1252) could not create or use Unicode cache directories or compile Unicode source paths. Added Python FFI tests `test_unicode_cache_dir` (now enabled on all Windows hosts) and `test_unicode_compile_cache_paths`, Rust test `unicode_cache_dir_and_compile_paths`, and mutation category `wide_fs_paths`.

## [0.5.0] - 2026-12-30

### Added
- **Scheduled continuous fuzzing**: `.github/workflows/fuzz.yml` builds and runs all Clang libFuzzer harnesses weekly (or on manual dispatch with a configurable duration), caches the corpus across runs, and uploads crash artifacts and corpus snapshots on failure.
- **Release supply-chain artifacts**: native releases now also publish an SPDX JSON SBOM, the pure-Python FFI wheel and the Rust FFI crate, generate SHA-256 checksums for every asset, and emit GitHub build-provenance and SBOM attestations (`gh attestation verify` instructions in `docs/verification.md`).
- **v1.0 readiness roadmap**: `ROADMAP.md` and milestone `v1.0.0` track the remaining compatibility-contract, platform-parity, MSVC link-cache, packaging, verification and production-soak gates.
- **Hardened C FFI and Python/Rust bindings**: the `fastci_ffi` shared library now exposes ABI v1 (`fastci_ffi_abi_version`, `FASTCI_FFI_ABI_VERSION 1`) with fixed-layout caller-owned result structs (`fastci_ffi_ccache_exec_ex` / `fastci_ffi_ccache_summary_ex`), `fastci_ffi_ccache_opts_init`, heap-owned JSON helpers (`fastci_ffi_ccache_exec_json` / `fastci_ffi_ccache_summary_json`) and `fastci_ffi_free`. Input validation rejects NULL/empty argv entries, oversized argc, invalid `verify_mode` and wrong `opts.struct_size` before spawning; legacy JSON buffers detect truncation instead of silently returning partial JSON (`FCI_ERR_LIMIT` with a valid minimal error object); JSON escaping is UTF-8 safe. The library hides internal symbols on Linux/macOS, embeds the UTF-8 manifest on Windows, ships in CMake install rules and native release archives, and is covered by C (`tests/test_ffi.c`), Python (`bindings/python`) and Rust (`bindings/rust/fastci-ffi`) tests.
- **Python binding** (`bindings/python/fastci_ffi`): stdlib-only `ctypes` package with typed dataclasses, `FastCiFFI` client and module-level helpers, library auto-discovery (`FASTCI_FFI_LIBRARY`, installed `fastci` layout, system path), exception mapping and thread-safe default client.
- **Rust binding** (`bindings/rust/fastci-ffi`): zero-dependency safe wrapper over the structured ABI with `FastCi`, `ExecOptions`, `ExecResult`, `Summary` and `Error` types.

### Changed
- The FFI shared library is built with hidden visibility, linker export lists (ELF version script / Mach-O exported symbols), stack protector and RELRO/NX flags, and installs alongside the CLI headers. `scripts/check-version.sh` now also checks the Python and Rust package manifests.
- Documentation now consistently refers to Statcache v5 (`FCS2`), updates the security policy/version support and verification matrix, and links the v1.0 roadmap.

### Fixed
- The heap JSON FFI helpers now always initialize `*result_len` to 0 before validating `result_json`, matching the documented output contract even when the output pointer is NULL; covered by a C FFI regression check.
- `version: source` in `action.yml` now installs the FFI shared library and headers (and the Windows import library), so Python/Rust discovery works for source installs; native release archives now include `include/fastci` headers and the Windows `fastci_ffi.lib` import library. Fil-C archives are explicitly documented as CLI-only.
- Python's FFI loader now resolves explicit relative library paths to absolute paths (required by `os.add_dll_directory`) and reports `add_dll_directory` failures instead of silently ignoring them. The Python binding docs and tests now accurately cover Windows host active-code-page limitations (tracked in #178).
- The default `FASTCI_BUILD_FFI=ON` shared library no longer breaks Linux builds: `slz`, `fastci_sjson` and `fastci_core` are compiled with position-independent code before being linked into `libfastci_ffi.so`, avoiding `relocation R_X86_64_PC32 ... recompile with -fPIC` link failures.
- JS/TS dependency scanning now tracks static `import`/`export ... from` declarations split across lines (`import x\nfrom './dep'`, `import x from\n './dep'`, `export *\nfrom './dep'`) and skips inline block comments between `from` and the module string. Previously these valid forms were missed, so pipeline jobs using `scan_deps` could restore stale cached output after editing an imported module.
- JS/TS dependency scanning now finds `require(...)` and dynamic `import(...)` calls across newlines, whitespace and comments (`/* ... */` / `//`), including plain template literals, while skipping calls inside strings/comments. Previously only same-line calls were detected, so changes to a dynamically imported module could restore stale cached pipeline output.
- Python dependency scanning now joins parenthesized import lists and backslash continuations across lines, hashes parent package `__init__.py` files for dotted imports, and resolves both the package base and the imported submodule for relative `from .pkg import name` imports. Previously `from pkg import (\n a,\n b)` missed `pkg/a.py`/`pkg/b.py`, `import pkg.a` missed `pkg/__init__.py`, and a relative import with an existing package initializer skipped the submodule, so pipeline jobs could restore stale cached outputs.
- `--verify-inputs fast` no longer trusts metadata alone for recently written files on buffered hashes or manifest records: `fci_statcache_hash_buffer_ex` and `fci_statcache_verify_record` now apply the same 2 s recent-file guard as `hash_file_ex` (verify the stored sample MAC or rehash). Two same-size writes within one filesystem clock tick could keep an identical metadata tuple and previously returned a stale digest from dependency scanning or accepted a stale manifest record. Regression: `test_statcache_recent_fast_guards`.
- Rust dependency scanning is now token-based: `env!`/`option_env!`, `include!`/`include_str!`/`include_bytes!`, `mod` declarations and `#[path = "..."]` attributes separated by newlines, comments or other whitespace are recognized. Previously the line-based scanner missed e.g. `env\n!("NAME")`, `include_str\n!("data.txt")` or `mod\nutil;`, so a changed variable or included file could return a stale cached executable. Non-literal include/env operands now make the compile uncached.

## [0.4.2] - 2026-12-13

### Fixed
- `CMAKE_<LANG>_LINKER_LAUNCHER=fastci` (set by the action's `enable-cmake-launcher`) works with MSVC and clang-cl: the direct launcher now accepts `link.exe` and `lld-link.exe`, which it used to reject as `unknown command`, failing CMake's compiler check before any project file was built. The link runs uncached, as under `fastci wrap --`.

## [0.4.1] - 2026-12-10

### Fixed
- WSL clock drift of several seconds after a VM suspend no longer disables caching: the mid-compile skew calibration now allows up to 60 s and is also applied to the directory-change preprocess probe. Genuinely future-dated inputs (the +1 h regression) still compile uncached.
- Rust `env!("NAME")` / `option_env!("NAME")` reads are now cache inputs: the dependency scanner records the literal names and the rustc key hashes each variable's presence and value. Changing a custom compile-time env variable now misses instead of returning a stale executable; non-literal operands compile uncached.
- Cargo `RUSTC_WRAPPER` builds are cacheable again: Cargo always passes `-L dependency=<target>/deps`, and the rustc argument parser rejected every `-L`, so all Cargo invocations were reported as unsupported. `-L dependency=` is now hashed as a key input (both separate and joined spellings) and native libraries found there (`.a`, `.lib`, `.so`, `.dylib`, `.dll`) are content-hashed, so a `#[link]` archive change invalidates the cache; `-l`, response files and other `-L` kinds still disable caching.
- WSL builds with the workspace on `/mnt/c` no longer report freshly written sources or headers as "input modified during compile" when the Windows host filesystem clock runs a few milliseconds ahead of the Linux wall clock. The compiler-exact cache guard is calibrated from the source/object timestamp skew while still rejecting genuinely future-dated inputs.

### Added
- **Benchmark methodology**: `.github/bench/real_world.py --repeats N` runs every tool N times, rotating the order of the tools from one run to the next, and reports the median; parity must hold on every run, and the uncached baseline is checked for reproducibility. The `real-world-bench` workflow uses 3 runs. `--linux-config defconfig` builds the x86_64 defconfig instead of tinyconfig plus the core subsystems (also a `workflow_dispatch` input)
- `tools/cachefuzz`: differential harness that compiles random include trees with and without a cache (FastCi, ccache, sccache) on MSVC, clang-cl, clang and gcc, and compares the objects byte for byte. Results are in the README.

### Changed
- **Release metadata gate**: CI checks that `CMakeLists.txt`, `include/fastci/types.h` and the `action.yml` default agree, and the release workflow refuses a tag that does not match the project version.
- **Reuse after include-path changes**: when a header is added, moved or deleted in a watched directory, the direct-mode manifest is invalidated. FastCi used to recompile straight away; it now runs a preprocess-only probe (`-M` on GCC/Clang, `/P` with `/showIncludes` on cl and clang-cl, plus the clang-cl depfile), builds the same key as a compile, and serves the cached object when it exists. Builds that pass `-MMD` skip the probe. The compiler's dependency list omits a file that was looked for and not found, so the key now also records, for every `__has_include`, `__has_include_next` and `__has_embed` operand in the dependencies, whether that name exists in each search directory (the dependencies' own directories, then the quote, `-I`, system and implicit directories). A source whose operand cannot be read, such as a macro, is not served by the probe. In `tools/cachefuzz` (seed 1, 50 scenarios x 8 steps) correct reuse is 93.5-97% on all four compilers, with no wrong hits. Keys of sources that use these operators change once.

### Fixed
- **Linux warm builds recompiled files while a static library was archived**: GNU `ar` and `ranlib` write the archive as a temporary `stXXXXXX` file (mode 0600) next to it. CMake puts `libfoo.a` next to its generated `config.h`, in a directory on the include path, so a compile that checked that directory while the archive was written saw a new name and dropped its manifest. In the curl benchmark 5-6 of 215 files recompiled on every warm build. These temporary files are now ignored. On a warm curl build at `-j4` (WSL, gcc 11) FastCi went from 0.6-1.0 s to 0.46-0.55 s, against 0.46-0.62 s for ccache 4.5, with 645 hits out of 645
- **Include-path probe on glibc systems**: glibc's `<sys/cdefs.h>` defines `__glibc_has_include` as an alias of `__has_include` and names `__has_include` in a comment, so the probe could never read every operand and never served a hit. Operands are now read through aliases and wrappers whose names contain `has_include`/`has_embed` (a wrapper must pass its own parameter straight through), and comments and string literals are skipped; anything else still makes the probe recompile
- **clang-cl stale objects with `#embed`**: `/showIncludes` does not list files read by `#embed`, so a changed embedded file returned the old object. On a miss FastCi now also asks clang-cl for a `/clang:-MD` depfile and merges it; compiles that already pass `/clang:-M*` options are not cached.
- **MSVC / clang-cl stale objects**: the dependency scanner now models `cl`'s search of the directories of the open includers (parent, grandparent, ...) for `#include "..."` before `/I`. A header found only there (e.g. `src/sub/a.h` including `src/b.h` without `/I`) was missing from the key, so editing it returned the old object. The scan is context-sensitive (a header is rescanned per distinct includer chain, with limits that fall back to an uncached compile), and MSVC dependency manifests written before this fix are no longer reused.
- Directives introduced by the digraph `%:` or the trigraph `??=` (`%:include`, `%:embed`, `%:define` for computed includes) are now recognised; `??/` trigraph line splices and trigraphs in header names make the compile uncached.
- Inline-assembly `.incbin` / `.include` hidden by string-literal concatenation (`".inc" "bin"`), line splices, macros or upper case now disable caching.
- `-I`/`-iquote`/`-isystem`/`-idirafter` naming a Clang header map (`.hmap` or any non-directory file) now compiles uncached instead of silently ignoring it.
- `-frecord-command-line`, `-frecord-gcc-switches`, `-grecord-command-line` and `-grecord-gcc-switches` add the output path and working directory to the key, because the object stores the command line.

## [0.3.0] - 2026-12-03

### Added
- **Distributed compilation phases 2 and 3**: deterministic `FCIA` input-tree archive transport discovered by the dependency scanner, MSVC (`cl`/`clang-cl`) and Rust (`rustc`) workers, optional toolchain tags and compiler binary digests, scheduler quotas/observability/persistence, and OS sandboxing (Linux `bwrap`, POSIX rlimits/`PR_SET_NO_NEW_PRIVS`, Windows Job Objects).
- **Worker sandbox hardening**: strict forwarded-flag denylist (driver-mode/Clang passthrough, dependency/serialize/optimization outputs, plugins, resource dirs), POSIX/Windows isolation, scrubbed cache/scheduler credentials for compiler children, and rejection of inline-assembly file directives.
- **Remote CAS integrity and liveness**: action-key blob sidecars/headers for compiler outputs, exclusive/no-replace staging commits, non-blocking connect timeouts, `poll()`-based idle handling, clean keep-alive framing, and no overwrite of visible blobs.

### Fixed
- Remote compiler cache hits now verify against the stored content BLAKE3 instead of the compiler action key, and distributed objects are published back to Remote CAS (previously 0% remote hits).
- Windows concurrent subprocess pipe inheritance no longer leaks sibling write handles; distributed compilation preserves `#line` markers/`source_location` and system-header diagnostics.
- Scheduler terminal jobs are evicted under queue pressure instead of locking new builds out for the full TTL.
- Path traversal hardening in Remote CAS GC, archive packing, DAG/archive dependency paths, Rust attributes, and distributed dependency scans (`#128`), plus the audit fixes tracked in `#127`.

## [0.2.0] - 2026-12-02

### Added
- **Distributed compilation (phase 1)**: transport-independent scheduler with capability matching, worker slots/leases, deterministic deadlines and idempotent jobs; authenticated HTTP/1.1 scheduler service; worker with CAS input fetch, BLAKE3 verification, isolated job directories, compiler heartbeat and checked object upload; `fastci cc` miss hook with scheduler/CAS upload, result verification and automatic local fallback. New CLI commands: `fastci dist-serve`, `fastci dist-worker`, `fastci dist-info`.
- **Distributed hardening**: strict request-head parser (`fuzz_dist_http`), bounded bodies/headers, non-blocking connect, absolute request deadlines, constant-time bearer token checks, strict request-key recomputation, forwarded-flag denylist, and empty replay blobs so a distributed miss becomes a normal local cache hit.
- **Verification pipeline**: CodeQL `security-extended` on push/PR/schedule, gating cppcheck with only third-party suppressions, TSan job for scheduler/HTTP/worker, and `docs/verification.md` with gating/advisory tools and suppression policy.

### Changed
- Distributed compilation is opt-in via `FASTCI_DIST_URL`, `FASTCI_DIST_TOKEN`, `FASTCI_DIST_CAS_URL`/`FASTCI_DIST_CAS_TOKEN` and `FASTCI_DIST_TIMEOUT_MS` (or the matching `fastci cc` flags). Without them the existing cache/build path is unchanged.
- Distributed mode is limited to cacheable preprocessed C/C++ on GCC/Clang; MSVC, Rust, depfiles/MJ, PCH/modules, debug, LTO and side outputs fall back locally.

### Fixed
- **Statcache lock imbalance**: `fci_statcache_hash_buffer_ex` unlocked before slot lookup and unlocked again later; found by TSan and fixed by holding the mutex across the lookup (`#122`).
- **Python absolute multi-imports**: `from pkg import a, b, c` now hashes `pkg/a.py`, `pkg/b.py` and `pkg/c.py` instead of only the entry file (`#123`).
- **Audited high-impact fixes** across OS PAL, dependency scanning, ccache, CAS, scheduler, reporting, CLI and benchmarks (`#121`), plus cache/HTTP framing regression reproducers.

## [0.1.1] - 2026-12-01

### Added
- **Final link cache**: `CMAKE_<LANG>_LINKER_LAUNCHER=fastci` (CMake 3.29+) caches executables and shared libraries by hashing compiler identity, linker flags, and every explicit input by content. MinGW `--out-implib` side outputs are restored, and unmodeled side outputs fall back to a direct link. The GitHub Action now exports the linker launchers with `enable-cmake-launcher`.
- **Opt-in preprocessed fallback (`FASTCI_PP_CACHE=1`)**: files with computed includes are hashed through the compiler's `-E -P` output instead of bypassing the object cache. Optimal for persistent warm caches; disabled by default to keep first-build overhead low.

### Fixed
- **Compiler diagnostics on cache hits**: GCC/Clang compiles now capture stderr and replay it on a hit, so warnings no longer disappear from cached builds. Entries stored without it are recompiled once.
- **`-v` / `-###` / `--verbose` are no longer cached**: their output names the compiler's install paths. A replayed (or, before the fix above, empty) copy made CMake detect no implicit include directories, so imported targets such as `SDL2::SDL2` added `-isystem <prefix>/include` and libstdc++'s `#include_next <stdlib.h>` failed.
- **Linux GCC 11 build**: zero-initialize `fci_stat_t` in `fci_walk_files_ex` before checking `st.exists` (`#17`).

## [0.1.0] - 2026-03-19

### Added
- **Installable GitHub Action (`action.yml`)**: Single-step `uses: seregonwar/FastCi@v0.1.0` composite action supporting Linux (`x86_64`/`aarch64`, native & Fil-C variants), macOS (`arm64`), and Windows (`x86_64`), with `SHA256SUMS.txt` verification, `actions/cache@v4` integration, and optional automatic `CMAKE_C_COMPILER_LAUNCHER` / `CMAKE_CXX_COMPILER_LAUNCHER` / `RUSTC_WRAPPER` / `FASTCI_REMOTE_CACHE` exports.
- **One-line Installers**: Cross-platform `scripts/install.sh` (Linux/macOS) and `scripts/install.ps1` (Windows PowerShell) with SHA-256 checksum verification.
- **Automated Multi-Target Release Pipeline (`.github/workflows/release.yml`)**: Builds and publishes signed-checksum archives for all 6 targets, including self-contained Fil-C runtime bundles (`libc.so`, `libpizlo.so`, `libyoloc.so` with `$ORIGIN/lib` RPATH verified standalone).
- **Brand Identity (`assets/`)**: Vector geometric logo (`logo.svg`), dark/light adaptive README banners (`banner-dark.svg`, `banner-light.svg`), and social preview (`social-preview.svg`).
- **Core DAG Scheduler & Content-Addressable Store (CAS)**:
  - Arena-backed `sJson` manifest parser (`fastci.json`) with matrix expansion, variable interpolation (`${matrix.*}`, `${env.*}`, `${workspace}`, `${os}`, `${arch}`, `${cpus}`), cycle detection, and critical-path priority scheduling with CPU/RAM admission control.
  - Pure C11 glob matching (`*`, `?`, `**`) and `!exclusion` patterns in `inputs` and `critical_inputs`, plus per-job `toolchain_cmd` fingerprinting.
  - High-throughput `slibz` `.slz` archive CAS with BLAKE3-256 integrity verification, zero-copy hardlink/atomic staging, Chrome Trace (`--trace`), JSON (`--report`), and Markdown (`--summary`) telemetry with runner cost multipliers (`1x` Linux / `2x` Windows / `10x` macOS).
- **Statcache v2 (`FCS2`)**: Persistent `(size, mtime_ns, ctime_ns, inode_id)` + hardware CRC32C 12 KiB head/mid/tail content sampling, configurable `--verify-inputs fast|sample|strict`, and per-job `"critical_inputs"`.
- **Multi-Threaded HTTP/1.1 Keep-Alive Remote CAS**:
  - `file://`, native C11 `http://` (connection-pooled Keep-Alive + `TCP_NODELAY` + automatic stale-socket retry), and `https://` (`curl` TLS + `0600` Bearer auth) backends.
  - Multi-threaded `fastci remote-serve` worker pool (`--workers N`, `--max-mb N` oldest-mtime eviction, `--token`, `--read-only`), `/healthz` probe, and authenticated JSON `/metrics` endpoint.
- **Direct Compiler Integration (`fastci wrap` / `fastci cc` / `CMAKE_C_COMPILER_LAUNCHER` / `RUSTC_WRAPPER`)**:
  - C/C++ (GCC, Clang, MSVC `cl.exe` with `/showIncludes` replay), Rust (`rustc` multi-artifact `.rlib`/`.rmeta`/`.d` + `--json=artifacts` stderr replay), Zig, Swift, and `esbuild`.
  - Bounded recursive `@file.rsp` response-file expansion (keeping original `argv` for child execution to respect Windows 32 KiB command-line limits).
  - Persistent real compiler version fingerprinting (`<cache_dir>/toolchains/<hex>.ver`) resilient to proxy shims (`rustup`, `xcrun`).
- **Multi-Language SIMD Dependency Scanner (`fastci deps`) & `fastci init`**:
  - Supports 10 language families: C/C++/ObjC/CUDA, Assembly (GAS/NASM/MASM), Rust, Go, Zig, Python, JS/TS/JSX/TSX, Java/Kotlin, C#/.NET, and Swift.
- **Hardware Assembly Kernels**:
  - Fil-C SaRCAsm (`src/asm/x86_64.s`, `src/asm/aarch64.s`), macOS Mach-O ARM64 (`src/asm/aarch64_darwin.s`), and Windows x64 MASM64 (`src/asm/x86_64_win64.asm`, SEH `PROC FRAME`).
- **Diagnostics & Fuzzing**:
  - `fastci doctor [--json]` environment, cache, toolchain, and Remote CAS diagnostics.
  - 4 libFuzzer harnesses (`fuzz_manifest`, `fuzz_statcache`, `fuzz_dep_scan`, `fuzz_http_route`) wired into CI.
- **Continuous Comparative Real-World Benchmarks**:
  - Automated benchmarks comparing CMake+Ninja vs `ccache`/FastCi, Cargo vs `sccache`/FastCi, and Gradle vs FastCi across Linux (Fil-C & native), macOS ARM64, and Windows MSVC+MASM64.
