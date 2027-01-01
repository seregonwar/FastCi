<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/banner-dark.svg">
    <img alt="FastCi — Cross-Platform Acceleration Engine for Modern CI/CD" src="assets/banner-light.svg" width="100%">
  </picture>
</p>

<p align="center">
  <a href="https://fastci.dev/"><img alt="Website & Docs" src="https://img.shields.io/badge/fastci.dev-docs-FF805D"></a>
  <a href="https://github.com/seregonwar/FastCi/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/seregonwar/FastCi/actions/workflows/ci.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/seregonwar/FastCi/actions/workflows/bench.yml"><img alt="Benchmarks" src="https://github.com/seregonwar/FastCi/actions/workflows/bench.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/seregonwar/FastCi/releases"><img alt="Release" src="https://img.shields.io/github/v/release/seregonwar/FastCi?include_prereleases&color=d9532f"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0-only" src="https://img.shields.io/badge/license-GPL--3.0--only-3b82f6"></a>
  <a href="Downloads"><img src="https://img.shields.io/github/downloads/seregonwar/FastCi/total?style=flat-square&color=brightgreen"></a>
</p>

<p align="center">
  <strong>A cross-platform acceleration engine for modern CI/CD pipelines.</strong><br>
  Strict C17 &amp; optional Assembly · Fil-C memory-safe C on Linux · Native MASM64 on Windows &amp; Mach-O ARM64 on macOS
</p>

<p align="center">
  <a href="#quick-start">Quick Start</a> &nbsp;·&nbsp;
  <a href="#benchmarks">Benchmarks</a> &nbsp;·&nbsp;
  <a href="#architecture">Architecture</a> &nbsp;·&nbsp;
  <a href="#multi-language-support">Languages</a> &nbsp;·&nbsp;
  <a href="#cli-reference">CLI</a> &nbsp;·&nbsp;
  <a href="#documentation">Docs</a> &nbsp;·&nbsp;
  <a href="#support--donations">Support</a>
</p>

---

FastCi is a standalone, minimal-resource execution engine written in strict **C17 + Assembly** designed to slash build latency and runner costs through **DAG scheduling**, **local & remote content-addressable caching (CAS)**, **tamper-aware persistent stat caching**, **native compiler integration**, and **platform-specific SIMD/hardware kernels**.

> [!WARNING]
> **Early Stage — Not Ready for Production (Pre-v1.0.0)**  
> FastCi is currently in early development. Interfaces, cache formats, and CLI flags may still change while stability and security hardening are in progress. Please wait until **v1.0.0** before using FastCi in production environments.

> [!NOTE]
> **FastCi does not replace GitHub Actions, GitLab CI, or LocalCI — it makes them faster and cheaper.**  
> Drop it into existing workflows as a DAG runner, a `CMAKE_C_COMPILER_LAUNCHER` / `RUSTC_WRAPPER` compiler cache, or a shared Remote CAS backend.

---

## Quick Start

### 1. GitHub Actions (1-Step Setup)

Works out of the box on `ubuntu-latest`, `macos-latest`, and `windows-latest` with `SHA256SUMS.txt` verification and `actions/cache@v4` wiring:

```yaml
- uses: seregonwar/FastCi@v0.6.0
  with:
    enable-cmake-launcher: 'true'   # default true: hybrid DAG + compiler/linker cache
    enable-rustc-wrapper: 'true'    # default true: hybrid DAG + Rust compiler cache
    verify-inputs: sample           # fast | sample | strict
    # Optional shared Remote CAS (automatically read-only on pull_request events):
    # remote-cache: ${{ vars.FASTCI_REMOTE_CACHE }}
    # remote-token: ${{ secrets.FASTCI_REMOTE_TOKEN }}
```

### 2. Install the CLI Locally

```bash
# Linux (x86_64 / aarch64) & macOS (arm64)
# Append --variant filc on Linux for the self-contained memory-safe Fil-C bundle
curl -fsSL https://raw.githubusercontent.com/seregonwar/FastCi/main/scripts/install.sh | sh
```

```powershell
# Windows (x86_64 MSVC + MASM64)
irm https://raw.githubusercontent.com/seregonwar/FastCi/main/scripts/install.ps1 | iex
```

> **Nightly prereleases**: the release workflow also publishes a daily 02:00 UTC
> change-gated prerelease (`vX.Y.Z-nightly.<date>.<run>`) only when `main` has
> commits since the latest published release; stable tags such as `v0.6.0`
> remain the recommended pins.

### 3. Accelerate Your Build Immediately

```bash
# Drop-in compiler + link cache for CMake + Ninja
# (GCC, Clang, MinGW and safe MSVC link.exe / lld-link / cl link-mode steps)
cmake -S . -B build -G Ninja \
  -DCMAKE_C_COMPILER_LAUNCHER=fastci -DCMAKE_CXX_COMPILER_LAUNCHER=fastci \
  -DCMAKE_C_LINKER_LAUNCHER=fastci -DCMAKE_CXX_LINKER_LAUNCHER=fastci
cmake --build build --parallel
```

> **Hybrid default:** `fastci init` generates DAG jobs that cache the whole build output (near-instant clean restore) *and* run supported C/C++ builds with FastCi compiler/linker launchers and Cargo with `RUSTC_WRAPPER=fastci`. A one-file edit therefore re-enters the DAG job but only recompiles affected translation units, while a clean warm job still restores directly from CAS. The GitHub Action enables these launchers by default (`enable-cmake-launcher`/`enable-rustc-wrapper: 'false'` opts out).

> **MSVC link steps** (`link.exe`, `lld-link.exe`, and `cl.exe` link mode) are cached fail-closed: simple EXE/DLL links fingerprint input objects, resources, `.drectve`-resolved CRT/SDK/static libraries, response files, toolchain identity and linker environment. Options or inputs that are ambiguous or unmodeled (incremental links, `/MAP`, `/DEBUG:FASTLINK`, `/PDBSTRIPPED`, `/ORDER`, signing/assembly inputs, unknown flags, unresolved default libraries) stay transparent direct pass-throughs. The compiler cache for `cl.exe` works normally and the link cache also covers GCC, Clang and MinGW.

```bash
# Drop-in compiler cache for Rust / Cargo
RUSTC_WRAPPER=fastci cargo build --release

# Or auto-generate and run a FastCi DAG pipeline for any repository
fastci init
fastci run fastci.json --verify-inputs sample --summary summary.md
```

### 4. Native FFI, Python & Rust Bindings

FastCi also ships an optional C ABI shared library (`fastci_ffi`, built by default with `FASTCI_BUILD_FFI=ON`) exposing the compiler cache and statistics to native hosts and language runtimes. A stdlib-only Python package (`bindings/python`) and a zero-dependency Rust crate (`bindings/rust/fastci-ffi`) are included, along with C ABI contract tests.

```python
from fastci_ffi import FastCiFFI, VerifyMode

client = FastCiFFI()  # or FastCiFFI("/path/to/libfastci_ffi.so")
result = client.ccache_exec(
    ["cc", "-c", "hello.c", "-o", "hello.o"],
    cache_dir=".fastci/cache",
    verify_mode=VerifyMode.SAMPLE,
)
print(result.cache_hit, result.exit_code)
```

Set `FASTCI_FFI_LIBRARY` (or use an installed `fastci` layout) and see [`docs/ffi.md`](docs/ffi.md) for the C ABI reference, hardening guarantees and Rust usage.

---

## Benchmarks

Every push to `main` runs reproducible cross-platform benchmarks across **all 6 GitHub-hosted targets** and publishes live charts, history, and JSON data to the orphan [`bench-data`](https://github.com/seregonwar/FastCi/tree/bench-data) branch (zero bot commits on `main`). Every build variant executes the produced binary or JAR and verifies its deterministic output checksum.

### Live Numbers (`main`)

| Benchmark | Latest Result |
| --- | --- |
| **CMake + Ninja** (32 C11 TUs) | <a href="docs/benchmarks.md"><img alt="CMake+Ninja restore" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fcmake-fastci.json&label=wrap"></a> |
| **Cargo** (3 crates, `RUSTC_WRAPPER`) | <a href="docs/benchmarks.md"><img alt="Cargo restore" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fcargo-fastci.json&label=wrap"></a> |
| **Java / Gradle** (24 classes) | <a href="docs/benchmarks.md"><img alt="Gradle DAG restore" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fgradle-fastci.json&label=DAG"></a> |
| **Linux x64 Fil-C** (12-job DAG) | <a href="docs/benchmarks.md"><img alt="Fil-C 12-job DAG" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Ffilc-dag.json&label=warm"></a> |
| **Windows x64 MASM64** (12-job DAG) | <a href="docs/benchmarks.md"><img alt="Windows MASM64 DAG" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fwindows-dag.json&label=warm"></a> |
| **Peak Memory** (warm DAG) | <a href="docs/benchmarks.md"><img alt="Peak RSS" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Frss.json&label=RSS"></a> |

### Real-World Open-Source Builds (Bit-for-Bit Parity Verified)

Measured on GitHub-hosted `ubuntu-24.04` (4 vCPU, GCC 13.3.0, `ccache 4.9.1`, `sccache 0.7.7`, commit `b8cf0c4`, [`.github/bench/real_world.py`](.github/bench/real_world.py)). Each time is the median of 3 runs per tool. Every run builds the baseline once and, for each cache, a cold build from an empty cache followed by a warm build into a freshly configured build directory; the order of the tools rotates from one run to the next, so no tool always runs first. Every generated `.o` file and final binary is SHA-256 checked against the first uncached `gcc` build on every cold and warm run, and the uncached build is checked for reproducibility across runs. The kernel is configured from `tinyconfig` with the core subsystems enabled (64-bit, printk, TTY, ELF, proc/sysfs/tmpfs, block layer, networking with INET and UNIX sockets, SMP and a few more; debug info, BTF, stack validation, GCC plugins, KASLR and IKCONFIG off for reproducibility). It is not a `defconfig` or distribution build; `--linux-config defconfig` (also a `workflow_dispatch` input) builds the x86_64 defconfig instead, which takes several hours with 3 runs.

| Project | TUs (`.o`) | Tool | Cold (s) | Cold vs Baseline | Warm (s) | Warm Speedup | Bit-for-Bit Parity (Cold / Warm) |
| --- | ---: | --- | ---: | ---: | ---: | ---: | --- |
| **Linux kernel 6.12.6 (tinyconfig + core, `vmlinux`)** | 872 | `baseline (gcc)` | 91.48s | ref | — | 1.0x | reference SHA-256 |
| Linux kernel 6.12.6 (tinyconfig + core, `vmlinux`) | 872 | **`fastci`** | **96.12s** | **+5.1%** | **10.16s** | **9.0x** | **EXACT / EXACT** |
| Linux kernel 6.12.6 (tinyconfig + core, `vmlinux`) | 872 | `ccache 4.9.1` | 127.15s | +39.0% | 8.52s | 10.7x | EXACT / EXACT |
| Linux kernel 6.12.6 (tinyconfig + core, `vmlinux`) | 872 | `sccache 0.7.7` | — | — | — | — | `error` (Kbuild) |
| **SQLite 3.47.2 (`sqlite3`)** | 2 | `baseline (gcc)` | 21.32s | ref | — | 1.0x | reference SHA-256 |
| SQLite 3.47.2 (`sqlite3`) | 2 | **`fastci`** | **21.18s** | **-0.7%** | **0.03s** | **848.7x** | **EXACT / EXACT** |
| SQLite 3.47.2 (`sqlite3`) | 2 | `ccache 4.9.1` | 21.36s | +0.2% | 0.03s | 748.4x | EXACT / EXACT |
| SQLite 3.47.2 (`sqlite3`) | 2 | `sccache 0.7.7` | 21.27s | -0.2% | 0.04s | 614.8x | EXACT / EXACT |
| **zstd 1.5.6 (`zstd`)** | 74 | `baseline (gcc)` | 19.70s | ref | — | 1.0x | reference SHA-256 |
| zstd 1.5.6 (`zstd`) | 74 | **`fastci`** | **19.58s** | **-0.6%** | **0.67s** | **29.5x** | **EXACT / EXACT** |
| zstd 1.5.6 (`zstd`) | 74 | `ccache 4.9.1` | 19.73s | +0.2% | 0.70s | 28.2x | EXACT / EXACT |
| zstd 1.5.6 (`zstd`) | 74 | `sccache 0.7.7` | 19.98s | +1.4% | 0.89s | 22.2x | EXACT / EXACT |
| **curl 8.11.1 (`curl`)** | 215 | `baseline (gcc)` | 6.84s | ref | — | 1.0x | reference SHA-256 |
| curl 8.11.1 (`curl`) | 215 | **`fastci`** | **7.18s** | **+4.9%** | **0.41s** | **16.9x** | **EXACT / EXACT** |
| curl 8.11.1 (`curl`) | 215 | `ccache 4.9.1` | 8.84s | +29.2% | 0.34s | 19.8x | EXACT / EXACT |
| curl 8.11.1 (`curl`) | 215 | `sccache 0.7.7` | 9.27s | +35.5% | 0.51s | 13.6x | EXACT / EXACT |

*Key takeaway*: on a cache miss `fastci` runs the compiler once and takes the dependency list from it (`-MD`), so cold builds stay within **-0.7% to +5.1%** of uncached `gcc` and save **31.0s** on the cold kernel build compared with `ccache` (+39.0%); `sccache` fails on Kbuild. Those historical runs used `sample` on every warm hit; the compiler wrapper (`fastci cc`/`wrap`) now defaults to exact-stat `fast` verification on POSIX (recent files still verify the sample MAC; Windows upgrades to `sample`), matching ccache's zero-read inode fast path while keeping content/MAC verification for metadata changes. `--verify-inputs sample` (or `FASTCI_VERIFY_INPUTS=sample`) remains available for NFS/SMB or sample-on-every-hit parity runs.

### Real-World Comparative Builds

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/real-builds-dark.svg">
  <img alt="FastCi real-world comparative build benchmarks: CMake+Ninja vs ccache/sccache/FastCi (compiler+link cache), Cargo vs sccache/FastCi, and Java/Gradle vs FastCi across Linux, Windows, and macOS" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/real-builds-light.svg">
</picture>

### Cross-Platform 12-Job DAG & Hardware ASM Kernels

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-dark.svg">
  <img alt="FastCi cross-platform 12-job DAG cold vs warm latency and hardware ASM kernel throughput across Linux Fil-C, Linux GCC, macOS ARM64, and Windows MSVC+MASM64" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-light.svg">
</picture>

<details>
<summary><strong>Historical Trend Across Recent <code>main</code> Commits</strong></summary>
<br>
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-dark.svg">
  <img alt="FastCi warm DAG latency and hardware CRC32C kernel throughput across recent commits on main" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-light.svg">
</picture>
</details>

<sub>Full tables, methodology, drift checks, and local reproduction steps: <a href="docs/benchmarks.md">docs/benchmarks.md</a>.</sub>

---

## Architecture

```mermaid
flowchart TD
  CI["GitHub Actions · GitLab CI · LocalCI"]
  CI --> Entry["fastci run (DAG)  /  fastci wrap (Compiler Cache)"]
  Entry --> Scan["Statcache v5 (FCS2) + SIMD Dep Scanner → BLAKE3-256 Action Key"]
  Scan --> Local["Local CAS (.slz + Hardlink / Atomic Move)"]
  Local <--> Remote["Remote CAS (HTTP/1.1 Keep-Alive · HTTPS · file:// · Redis · S3 gateway)"]
  Local -->|Hit| Out["Zero-Copy Restore + Stdout/Stderr Replay"]
  Local -->|Miss| Exec["Critical-Path DAG Scheduler + Direct-Spawn"]
  Exec --> Local
```

### Platform Targets & Assembly Kernels

Built under `-Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion` (MSVC `/W4 /WX`) with zero external runtime dependencies beyond its vendored C libraries — **[sJson](https://github.com/seregonwar/sJson)** (arena-backed JSON) and **[slibz](https://github.com/seregonwar/slibz)** (multi-threaded `.slz` LZ4 archiver):

| Target | Toolchain & Safety Runtime | Assembly Kernels | Runner Billing Weight |
| --- | --- | --- | ---: |
| **Linux `x86_64` (Fil-C)** | **Fil-C** (`InvisiCaps + FUGC`, `FUGC_VERIFY=1`) | SaRCAsm ELF x86_64 (SSE2 / SSE4.2) | `1x` |
| **Linux `aarch64` (Fil-C)** | **Fil-C** (`InvisiCaps + FUGC`, `FUGC_VERIFY=1`) | SaRCAsm ELF ARM64 (NEON / ARMv8 CRC32) | `1x` |
| **Linux `x86_64` / `aarch64`** | GCC / Clang (`-O3`, ASan/UBSan in CI) | Native ELF x86_64 & ARM64 | `1x` |
| **macOS `arm64`** | Apple Clang | Native Mach-O ARM64 (generated from `src/asm/aarch64.s`) | `10x` |
| **Windows `x86_64`** | MSVC + **MASM64 (`ml64.exe`)** | Native Win64 SEH `PROC FRAME` (`src/asm/x86_64_win64.asm`) | `2x` |

**Hardware kernels & Fil-C scope**: 7-round **BLAKE3** SIMD (`SSE2`/`NEON`), 4x unrolled hardware **CRC32C** (`32 B/iter`), 2x unrolled SIMD/SWAR **`find_byte`**, and 128-bit **`mix64`**. In Fil-C builds, memory safety covers **all C code** (including vendored `sJson` and `slibz`), **not** the optional hand-written assembly kernels (`src/asm/`, ~2.4k LOC linked per target / ~7.3k LOC across all architectures). Pass `-DFASTCI_ASM=OFF` to build a 100% pure Fil-C memory-safe binary using the portable C fallback kernels. Note also that hashing/CRC32C is only a small fraction of end-to-end compile wall-clock time; real-world end-to-end benchmarks (Linux kernel, SQLite, zstd, curl) with bit-for-bit output parity against `ccache` and `sccache` are tracked under `benchmarks/`.

### Cache Correctness (Statcache v5 `FCS2`)

FastCi never blindly trusts `(mtime, size)` alone. `statcache.bin` format v5 (`FCS2`) records `(size, mtime_ns, ctime_ns, inode_id, change_id)` alongside a 128-bit **keyed BLAKE3-256 sample MAC** (random per-cache 32-byte key stored in the header) to detect in-place edits that preserve both file size and timestamp. Files up to 4 KiB are covered in full; larger files sample 1 KiB head, middle, and tail windows plus a key-derived secret interior window. Recently modified files (within 2 s) never take the metadata-only `fast` path: they verify the stored sample MAC or re-hash. `change_id` is the NTFS USN on Windows (monotonic per write, immune to the ~15.6 ms clock-tick granularity of the change time) and 0 on POSIX, where `ctime_ns` already changes on every write.

| Mode (`--verify-inputs` / `FASTCI_VERIFY_INPUTS`) | Behavior | Best For |
| --- | --- | --- |
| `fast` | Exact file identity: `(size, mtime_ns, ctime_ns, inode_id, change_id)`; recently modified files verify the sample MAC; on Windows upgraded to `sample` because some filesystems expose no reliable monotonic file id | Trusted local filesystems (NTFS, ext4, APFS) |
| `sample` *(pipeline default)* | Identity + keyed BLAKE3-256 sample MAC (full coverage up to 4 KiB; 4 × 1 KiB head/mid/tail/secret-interior windows above 4 KiB) | Everyday CI, NFS/SMB shares & developer builds |
| `strict` | Full **BLAKE3-256** re-hash of every input | Release builds & high-assurance pipelines |

`fastci run` / manifests / the GitHub Action default to `sample`. The compiler wrapper (`fastci cc`/`wrap`, CMake and Cargo launchers) defaults to `fast` on POSIX when `FASTCI_VERIFY_INPUTS` is unset so warm compile hits avoid re-opening every header; recent files still sample-verify, metadata changes rehash, and Windows transparently upgrades `fast` to `sample`. Use `sample`/`strict` for NFS/SMB shares or when you want per-hit content verification.

Additional correctness guarantees:
- **Per-job `"critical_inputs"`**: Always forces full BLAKE3-256 hashing regardless of the global verification mode.
- **Globs & exclusions**: Pure C17 `*`, `?`, `**`, and `!exclude` pattern matching in `inputs` and `critical_inputs`.
- **Shim-resilient compiler fingerprinting**: Caches real compiler identity (`rustc -vV`, `zig version`, MSVC `cl` banner, `--version`) rather than hashing proxy wrappers like `rustup` or `xcrun`.
- **Response-file expansion (`@file.rsp`)**: Bounded recursive parsing in `fastci wrap` for cache keying while passing original unexpanded `argv` to the compiler (respecting Windows' 32 KiB command-line limit).
- **Final link cache**: Set `CMAKE_<LANG>_LINKER_LAUNCHER=fastci` (CMake 3.29+) to reuse executables/shared libraries. Link keys hash every object/library/`-Wl`/`-Xlinker` input by content (including thin archives and ld scripts) and ignore build-directory paths; MinGW `--out-implib` side outputs are restored too. The driver's `-###` expansion is cached (CRC32C-checked, keyed by compiler/toolset/argv/cwd/environment) so warm link hits do not re-spawn Clang/Fil-C just to rediscover implicit crt/libc inputs; those inputs are still re-hashed every lookup. MSVC `link.exe`/`lld-link.exe` and `cl.exe` link mode cache safe links with `.drectve` `/DEFAULTLIB` closure over CRT/SDK/static libraries, toolchain identity and linker environment (`LIB`, `/LIBPATH`, `INCLUDE`, `LINK`/`_LINK_`, VC/SDK vars); DLL import-library/export, PDB and manifest side outputs are restored, and unmodeled links fall back directly.
- **Local CAS quarantine/self-heal**: corrupted local action metadata/archives (schema mismatch, missing archive, BLAKE3 mismatch, extract failure) are moved to `<cache>/quarantine/<event>/` and treated as a miss that recompiles; missing metadata stays a clean miss for in-flight puts. GC/stats exclude quarantine from the live budget and report `quarantined_entries`/`quarantined_bytes`; `fastci cache clear` removes it.
- **External dependency scanner hooks**: top-level manifest `"hooks"` plus job `"dep_hook"` (or unique `"lang"` binding), with direct-exec shell-free runner, sanitized environment, workspace cwd, bounded timeout/output and strict JSON stdout protocol (`dependencies`, `cacheable`, `digest_inputs`, `reason`); all failures fail closed to uncacheable/opaque. Hook identity, executable content, dependencies and digest inputs enter cache keys; `FASTCI_HOOKS_FILE`/`FASTCI_DEP_HOOK` configure compiler-cache hooks (including a hook-only path for unsupported source languages). See [`docs/hooks.md`](docs/hooks.md).
- **Compiler-exact dependency discovery**: `fastci cc` does **not** guess C/C++ `#include` resolution by hand. On a cache miss it runs the real compiler once (reusing existing `-MD`/`-MMD -MF` flags, injecting `-MD -MF` on GCC/Clang, or `/showIncludes` on MSVC, plus a `/clang:-MD` depfile on clang-cl because `/showIncludes` omits `#embed` files), parses the compiler's exact resolved header list, and saves a self-contained manifest for sub-millisecond direct-mode warm hits — including computed `#include` macros (e.g. Linux kernel `kconfig`, Lua `LUA_USER_H`) natively.

### Differential Test Against ccache and sccache (`tools/cachefuzz`)

[`tools/cachefuzz`](tools/cachefuzz/README.md) generates random include trees from a seed. Between builds it changes, shadows, deletes, renames and moves headers, changes `#embed` data, and creates or deletes `__has_include` targets. Each build is compiled once without a cache and once through each cache, and the objects are compared byte for byte. A **wrong hit** is a cache hit whose object is not the one the compiler produces.

Measured on Windows 11 with `--scenarios 50 --steps 8 --seed 1`, which gives 450 builds per compiler. Toolchains: MSVC 19.44, clang/clang-cl 20.6.0 and MSYS2 gcc 16.2.0. Caches, all with default settings: FastCi at the commit that last updated these tables, ccache 4.14.3 (MSYS2) and sccache 0.20.1.

| Compiler | FastCi wrong hits | ccache wrong hits | sccache wrong hits |
| --- | --- | --- | --- |
| MSVC `cl` | **0** | 63 (in 18 of 50 trees) | 84 (in 20 of 50 trees) |
| `clang-cl` | **0** | 17 (in 7 of 50 trees) | 40 (in 17 of 50 trees) |
| `clang` | **0** | 18 (in 5 of 50 trees) | 42 (in 17 of 50 trees) |
| `gcc` | **0** | 18 (in 5 of 50 trees) | 42 (in 17 of 50 trees) |

| Compiler | FastCi correct reuse | ccache correct reuse | sccache correct reuse |
| --- | --- | --- | --- |
| MSVC `cl` | **95.7%** | 76.5% | 65.8% |
| `clang-cl` | 93.5% | **95.2%** | 88.2% |
| `clang` | **97.0%** | 93.0% | 87.1% |
| `gcc` | **96.9%** | 92.7% | 86.5% |

*Correct reuse* is the share of builds that the cache could have served (the same object was already built earlier in the tree) and did serve correctly. When a header is added, moved or deleted near the include path, FastCi does not recompile straight away: it runs the preprocessor only, gets the exact dependency list from the compiler, and serves the cached object if that key exists. The compiler's list names only the files it found, so for every `__has_include`, `__has_include_next` and `__has_embed` operand in the dependencies FastCi also records whether that name exists in each search directory, and that goes into the key. When it cannot read an operand (a macro, for example) it recompiles instead. In this run, every tree where ccache went wrong started with a file that ccache did not look for: a header added or moved into a folder that is searched first (18 trees), or a `__has_include` target that was created (17). For sccache, the first wrong hit in a tree followed a header shadowed in a folder searched first (25 trees), changed `#embed` data (19), a created `__has_include` target (19), or a header that was moved, renamed or deleted (7). One sccache wrong hit came on a tree's first build.

The harness also caught two FastCi regressions before this run: 13 wrong hits at `787dcb8` (MSVC and clang-cl, headers found in the includer's folder) and 10 at `64d012a` (clang-cl, `#embed` data missing from `/showIncludes`). Both are fixed. To reproduce any line, run `python tools/cachefuzz/cachefuzz.py`. A failing tree can be rebuilt from its seed.

### Shared Remote CAS for Ephemeral CI Runners

Share build outputs and compiler-cache entries across ephemeral GitHub Actions, GitLab CI, and LocalCI runners:

- **Backends**: Native C17 **`http://`** (POSIX + Winsock2 with **Keep-Alive connection pooling** and `TCP_NODELAY`), **`https://`** (TLS + `0600` Bearer config), **`file://`** (NFS/SMB/shared volumes), plus pluggable **Redis RESP2** (`redis://[user[:password]@]host[:port][/prefix]`, plaintext only, `rediss://` rejected) and **S3-compatible gateway** (`s3://bucket[/prefix]?endpoint=http(s)://...&region=...`, path-style, Bearer token, no AWS SigV4, https via `curl`) adapters. `FASTCI_REMOTE_URL` aliases `FASTCI_REMOTE_CACHE`; Redis/S3 support `FASTCI_REDIS_USERNAME`/`FASTCI_REDIS_PASSWORD` and `FASTCI_S3_ENDPOINT` fallbacks.
- **Built-in Server**: `FASTCI_REMOTE_TOKEN="$SECRET" fastci remote-serve --host 0.0.0.0 --port 8980 --dir /var/cache/fastci --workers 16 --max-mb 20480` with bounded thread pool, oldest-`mtime` quota eviction, `/healthz`, and authenticated JSON `/metrics`. (Always prefer `FASTCI_REMOTE_TOKEN` / `FASTCI_DIST_TOKEN` env vars over CLI `--token`/`--remote-token`, which are visible in `ps` before startup.)
- **Cryptographic Verification & PR Isolation**: Every downloaded archive is verified locally against its **BLAKE3-256** digest before commit and transfers enforce absolute deadlines plus 16 MiB metadata / 256 MiB body caps (failed/oversized downloads are cleaned up). Use `--remote-read-only` (`FASTCI_REMOTE_READ_ONLY=1` - automatic on `pull_request` in the GitHub Action) so untrusted forks can read hits without writing to the shared cache. See [`docs/remote-cache.md`](docs/remote-cache.md) for backend syntax, safety limits and limitations.

### Windows CI Cost Reduction (2x Billed Minutes — Safe by Default)

| Windows CI Bottleneck | FastCi Solution |
| --- | --- |
| No inline ASM on MSVC x64 | Dedicated **MASM64** kernels (`src/asm/x86_64_win64.asm`, SEH `PROC FRAME`) |
| Repeated full-file hashing on NTFS | Persistent **`statcache.bin` v5 (`FCS2`)** with NTFS USN identity + keyed BLAKE3-256 sample MAC |
| Heavy NTFS copy & AV I/O churn | Zero-copy **`CreateHardLinkW`** staging + **`MoveFileExW`** restore + UTF-16 wide Win32 paths + `FILE_FLAG_SEQUENTIAL_SCAN` |
| `cmd.exe /d /c` process spawn tax | **Direct-spawn** `CreateProcessW` (`CREATE_NO_WINDOW`, UTF-16 argv/env/cwd) for metachar-free commands, with automatic `.cmd`/`.bat` fallback |
| Windows Defender exclusions | **Off by default** — opt-in via `fastci emit-gha --unsafe-win-defender-exclude`, always gated by `github.event_name != 'pull_request'` |

Reports (`--report`, `--summary`) track runner-weighted billed milliseconds saved (`1x` Linux / `2x` Windows / `10x` macOS), statcache tamper detections, and Remote CAS transfer volume. `fastci report` adds a local cache breakdown (hit/miss, per-tool stats, heaviest entries and near-hit candidates), and `fastci metrics` exports cache/CAS counters as Prometheus 0.0.4 or OTLP JSON; see [`docs/reporting.md`](docs/reporting.md).

---

## Multi-Language Support

| Language / Ecosystem | SIMD Dep Scanner (`fastci deps` / `scan_deps`) | Compiler Cache (`fastci wrap`) | Auto-Init (`fastci init`) |
| --- | --- | --- | --- |
| **C / C++ / ObjC / CUDA** | `#include` (comment-stripped, cycle-safe) | `gcc`, `clang`, `cl.exe` (`/showIncludes` replay) | `CMakeLists.txt` |
| **Assembly (GAS / NASM / MASM)** | `.include`, `%include`, `INCLUDE` | `gcc` / `clang` `.s`/`.S` | via CMake |
| **Rust** | `mod`, `include!`, `include_str!`, `include_bytes!` | `rustc` & `RUSTC_WRAPPER` (`.rlib`/`.rmeta`/`.d` + JSON stderr replay) | `Cargo.toml` |
| **Go** | Package siblings, local imports, `//go:embed` | DAG + CAS + statcache | `go.mod` |
| **Zig** | `@import`, `@embedFile` | `zig cc`/`c++`, `zig build-obj/lib/exe` | `build.zig` |
| **Python** | `import`, `from ... import` (incl. relative) | DAG + CAS + statcache | `pyproject.toml` / `requirements.txt` |
| **JavaScript / TypeScript** | `import`, `export ... from`, `require(...)` | `esbuild --outfile=` | `package.json` |
| **Java / Kotlin** | `import` (recursive source roots) | DAG + CAS + statcache | `pom.xml` / `build.gradle(.kts)` |
| **C# / .NET** | `using` + project sibling sources | DAG + CAS + statcache | `*.sln` / `*.csproj` |
| **Swift** | `import` + module sibling sources | `swiftc` | `Package.swift` |

`fastci init` auto-discovers build systems beyond the original set (CMake, Make including Linux kernel trees, Meson, Ninja, Cargo, Go, Zig, Python, `package.json` scripts, Maven, Gradle, .NET, Swift and Xcode), generates refined manifests with source-glob/config inputs and per-module outputs or a Linux kernel out-of-tree `linux-kernel-build` job, classifies steps as cacheable/uncacheable with reasons, and emits a deterministic heuristic impact estimate. `fastci init --json` is read-only analysis that never writes `fastci.json`; without `--force`, an existing manifest is analyzed in place instead of overwritten. External dependency scanner hooks extend pipeline and compiler caching to other languages (see [`docs/hooks.md`](docs/hooks.md)).

---

## CLI Reference

| Command | Purpose |
| --- | --- |
| `fastci init [--dir DIR] [-o fastci.json] [--force] [--json]` | Discover build systems/ecosystems, classify step cacheability with reasons and a heuristic impact estimate, and generate `fastci.json` (`--json` is read-only analysis and never writes a manifest; existing manifests are analyzed unless `--force`) |
| `fastci run <file>` | Execute DAG with local/remote CAS (`http`/`https`/`file`/`redis`/`s3`), `--verify-inputs`, `--trace`, `--report`, `--summary`; supports manifest `hooks` + job `dep_hook` |
| `fastci validate <file>` / `plan <file>` | Validate manifest schema/cycles and print topological execution plan |
| `fastci wrap -- <tool> <args...>` | Cache compiler invocations and final links (`cc`, `c++`, `cl.exe`, `link.exe`, `lld-link.exe`, `rustc`, `zig`, `swiftc`, `esbuild`); external scanner hooks via `FASTCI_HOOKS_FILE` / `FASTCI_DEP_HOOK` |
| `fastci remote-serve` | Start the built-in multi-threaded HTTP/1.1 Keep-Alive Remote CAS server |
| `fastci doctor [--json]` | Inspect SIMD/ASM support, local CAS health, toolchains, and Remote CAS latency |
| `fastci deps [opts] <files...>` | Run the 10-language SIMD dependency scanner (`--lang auto`, `--json`) |
| `fastci stats` / `fastci cache <stats\|zero\|gc\|clear>` | Inspect compiler-cache/local CAS usage or evict entries to `--max-mb N` (quarantine is preserved by GC and removed by `clear`) |
| `fastci report [--cache-dir DIR] [--top N] [--json]` | Rich local cache report: hits/misses, per-tool breakdown, time saved, heaviest entries, near-hit candidates |
| `fastci metrics [--cache-dir DIR] [--format prometheus\|otel-json]` | Export cache/CAS stats as deterministic Prometheus 0.0.4 or OpenTelemetry OTLP JSON metrics |
| `fastci pack` / `unpack` / `hash` | Direct `slibz` `.slz` archiving (`lz4`/`store`/`zstd`) and BLAKE3-256 hashing |
| `fastci emit-gha -f fastci.json` | Generate a hardened GitHub Actions workflow (Defender exclusion off by default) |
| `fastci bench [--iters N] [--json]` | Run hardware ASM, `sJson`, `slibz`, statcache, and CAS microbenchmarks |

<details>
<summary><strong>Common CLI Workflows &amp; Example <code>fastci.json</code> Manifest</strong></summary>

```bash
# Authenticate via environment variables (recommended — avoids token exposure in ps)
export FASTCI_REMOTE_TOKEN="<your-secret-token>"

# Run pipeline with Remote CAS, Chrome Trace, JSON telemetry & Markdown summary
fastci run fastci.json --verify-inputs sample \
  --remote-cache http://cache.internal:8980 \
  --trace trace.json --report report.json --summary summary.md

# Start built-in Remote CAS server (16 workers, 20 GiB quota, Bearer auth via FASTCI_REMOTE_TOKEN)
fastci remote-serve --host 0.0.0.0 --port 8980 --dir /var/cache/fastci \
  --workers 16 --max-mb 20480

# Check host SIMD kernels, local CAS, detected compilers & Remote CAS RTT
fastci doctor --json

# Manage local CAS storage
fastci cache stats --cache-dir .fastci/cas
fastci cache gc --cache-dir .fastci/cas --max-mb 1024

# Analyze a workspace without writing fastci.json, inspect cache report & export metrics
fastci init --dir . --json
fastci report --cache-dir .fastci/cache --top 20
fastci metrics --cache-dir .fastci/cache --format prometheus
```

```json
{
  "version": "1",
  "name": "example-pipeline",
  "cache_dir": ".fastci/cas",
  "jobs": [
    {
      "id": "build-${matrix.arch}",
      "matrix": { "arch": ["x64", "arm64"] },
      "cmd": ["cmake", "--build", "build-${matrix.arch}", "--parallel"],
      "inputs": ["src/**/*.c", "include/**/*.h", "!src/**/generated_*.c"],
      "critical_inputs": ["CMakeLists.txt"],
      "scan_deps": ["src/main.c"],
      "include_dirs": ["include"],
      "outputs": ["build-${matrix.arch}/app"],
      "cpu_slots": 2,
      "mem_mb": 256
    },
    {
      "id": "package",
      "needs": ["build-x64", "build-arm64"],
      "cmd": ["fastci", "pack", "dist/release.slz", "build-x64/app", "build-arm64/app"],
      "inputs": ["build-x64/app", "build-arm64/app"],
      "outputs": ["dist/release.slz"]
    }
  ]
}
```

</details>

---

## Build from Source

```bash
git clone --recursive https://github.com/seregonwar/FastCi.git
cd FastCi
```

**With Fil-C (Linux `x86_64` / `aarch64`, memory-safe C; pass `-DFASTCI_ASM=OFF` to exclude the ~2.4k LOC target assembly kernels for a 100% pure Fil-C binary):**

```bash
CC=/path/to/filc/build/bin/clang \
cmake -S . -B build-filc -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_ASM_COMPILER=/path/to/filc/build/bin/clang
cmake --build build-filc -j
ctest --test-dir build-filc --output-on-failure
```

**With Native Toolchain (Linux GCC/Clang, macOS ARM64, Windows MSVC + MASM64):**

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFASTCI_ASM=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Security hardening includes Fil-C `FUGC_VERIFY=1` validation, ASan/UBSan builds (`-DFASTCI_SANITIZE=ON`), and 6 libFuzzer targets (`-DFASTCI_FUZZ=ON`: manifest, statcache, dependency scanner, HTTP route, distributed HTTP and hook parsers) exercised by CI smoke runs plus a weekly scheduled continuous fuzzing workflow. See [`SECURITY.md`](SECURITY.md) for the full threat model and vulnerability reporting policy.

---

## Documentation

**Website & Documentation:** [fastci.dev](https://fastci.dev/) · **Docs Hub:** [fastci.dev/docs](https://fastci.dev/docs/) · **AI / LLM Specs:** [`llms.txt`](https://fastci.dev/llms.txt) · [`llms-full.txt`](https://fastci.dev/llms-full.txt) · [`fastci.schema.json`](https://fastci.dev/schema/fastci.schema.json)

| Guide | Topics Covered |
| --- | --- |
| [FastCi Web Docs & Playbook](https://fastci.dev/docs/performance-playbook.html) | High-performance CI playbook, DAG design, Windows 2&times;/macOS 10&times; cost reduction, and AI authoring guide |
| [`docs/github-actions.md`](docs/github-actions.md) | `seregonwar/FastCi@v0.6.0` Action inputs/outputs and CMake, Cargo, Gradle & DAG recipes |
| [`docs/dashboard.md`](docs/dashboard.md) | Native Rust + GPUI dashboard: GitHub accounts, projects, CI runs, saved time, keyboard shortcuts and secure private-LAN Compile/Publish workers |
| [`docs/ffi.md`](docs/ffi.md) | C ABI reference, Python (`ctypes`) and Rust bindings, ownership/truncation/thread-safety guarantees |
| [`docs/remote-cache.md`](docs/remote-cache.md) | `fastci remote-serve`, HTTP/1.1 Keep-Alive, Redis RESP2 and S3-compatible gateway adapters, deadlines/caps, TLS setup & PR isolation |
| [`docs/reporting.md`](docs/reporting.md) | `fastci report`, Prometheus/OTLP `fastci metrics`, and read-only `fastci init --json` workspace analysis |
| [`docs/hooks.md`](docs/hooks.md) | External dependency scanner hooks: manifest `hooks`/`dep_hook`, strict JSON protocol, sanitized runner, key contribution and limitations |
| [`docs/CONTRACTS.md`](docs/CONTRACTS.md) | Frozen v1 compatibility contracts for manifest, FCDM v3, FCS2 v5, CAS schema 1, Remote CAS protocol v1, FCIA v1 and FFI ABI v1 |
| [`docs/benchmarks.md`](docs/benchmarks.md) | Continuous benchmark methodology, comparative build results & local reproduction |
| [`docs/cache-safety.md`](docs/cache-safety.md) | Cache-key invariants, statcache/hooks/quarantine/remote-CAS trust model and the PR checklist for cache changes |
| [`docs/verification.md`](docs/verification.md) | Hardening matrix: sanitizers, Fil-C, CodeQL, cppcheck, TSan, contract mismatch tests, Safe C adoption rules and release gates |
| [`SECURITY.md`](SECURITY.md) | Memory safety, path-traversal defense, cache integrity, Defender policy & reporting |
| [`SUPPORT.md`](SUPPORT.md) | Official v1.0 platform support matrix, per-platform limitations and non-goals |
| [`ROADMAP.md`](ROADMAP.md) | Current baseline, v0.6.0 additions, recent hardening and v1.0.0 readiness checklist |
| [`CHANGELOG.md`](CHANGELOG.md) | Release history and unreleased feature/fix batch |
| [`LICENSE`](LICENSE) | GNU General Public License v3.0 (`GPL-3.0-only`) |

---

## Support & Donations

If FastCi saves you CI minutes or Windows runner costs, consider supporting development:

<p>
  <a href="https://ko-fi.com/seregon"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support%20Seregon-FF5E5B?logo=ko-fi&logoColor=white"></a>
  <a href="https://paypal.me/seregonwar"><img alt="PayPal" src="https://img.shields.io/badge/PayPal-Donate-00457C?logo=paypal&logoColor=white"></a>
  <a href="https://www.seregonwar.com/donations"><img alt="More Donation Options" src="https://img.shields.io/badge/Donations-seregonwar.com-1C1A18"></a>
</p>

## Licensing

FastCi is licensed exclusively under the **GNU General Public License v3.0 (`GPL-3.0-only`)** — see [`LICENSE`](LICENSE). No Contributor License Agreement (CLA) is required.

Copyright (c) 2026 Seregon.
