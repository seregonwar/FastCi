<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/banner-dark.svg">
    <img alt="FastCi — Cross-Platform Acceleration Engine for Modern CI/CD" src="assets/banner-light.svg" width="100%">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/seregonwar/FastCi/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/seregonwar/FastCi/actions/workflows/ci.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/seregonwar/FastCi/actions/workflows/bench.yml"><img alt="Benchmarks" src="https://github.com/seregonwar/FastCi/actions/workflows/bench.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/seregonwar/FastCi/releases"><img alt="Release" src="https://img.shields.io/github/v/release/seregonwar/FastCi?include_prereleases&color=f59e0b"></a>
  <a href="docs/benchmarks.md"><img alt="CMake+Ninja restore" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fcmake-fastci.json"></a>
  <a href="docs/benchmarks.md"><img alt="Cargo restore" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fcargo-fastci.json"></a>
  <a href="docs/benchmarks.md"><img alt="Gradle DAG restore" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fgradle-fastci.json"></a>
  <a href="docs/benchmarks.md"><img alt="Fil-C 12-job DAG" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Ffilc-dag.json"></a>
  <a href="docs/benchmarks.md"><img alt="Windows MASM64 DAG" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fwindows-dag.json"></a>
  <a href="docs/benchmarks.md"><img alt="Peak RSS" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Frss.json"></a>
  <a href="LICENSE"><img alt="License: GPLv3 / Commercial" src="https://img.shields.io/badge/license-GPLv3%20%7C%20Commercial-blue"></a>
  <a href="https://ko-fi.com/seregon"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support%20Seregon-FF5E5B?logo=ko-fi&logoColor=white"></a>
  <a href="https://paypal.me/seregonwar"><img alt="PayPal" src="https://img.shields.io/badge/PayPal-Donate-00457C?logo=paypal&logoColor=white"></a>
</p>

**A cross-platform acceleration engine for modern CI/CD pipelines.**

FastCi is a standalone, strict C11 + Assembly execution engine designed to slash build latency and runner resource consumption through **DAG scheduling**, **local & remote content-addressable caching (CAS)**, **tamper-aware persistent stat caching**, **native compiler integration**, and **platform-specific Assembly optimizations** — compiled with **Fil-C** (**InvisiCaps + FUGC + SaRCAsm**) on Linux (`x86_64`, `aarch64`) and native toolchains on macOS (`arm64`) and Windows (`x86_64` MSVC + **MASM64**).

> **It does not replace GitHub Actions. It does not replace GitLab CI. It makes them faster and cheaper.**  
> FastCi stays an independent acceleration engine you can drop into GitHub Actions, GitLab CI, LocalCI, or local developer machines as a DAG runner, a `CMAKE_C_COMPILER_LAUNCHER` / `RUSTC_WRAPPER` compiler cache, or a shared Remote CAS backend.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/real-builds-dark.svg">
  <img alt="FastCi real-world comparative build benchmarks: CMake+Ninja vs ccache/FastCi, Cargo vs sccache/FastCi, and Java/Gradle vs FastCi across Linux, Windows, and macOS" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/real-builds-light.svg">
</picture>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-dark.svg">
  <img alt="FastCi cross-platform 12-job DAG cold vs warm latency and hardware ASM kernel throughput across Linux Fil-C, Linux GCC, macOS ARM64, and Windows MSVC+MASM64" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-light.svg">
</picture>

<sub>Redrawn automatically on every push to `main` across all 6 GitHub-hosted targets (`bench-data` branch — zero bot commits on `main`): [methodology, real-world comparisons & full tables](docs/benchmarks.md).</sub>

## Install & Use in GitHub Actions (1-Step)

Drop FastCi straight into any GitHub Actions workflow (`ubuntu-latest`, `macos-latest`, `windows-latest`) with automatic `SHA256SUMS.txt` verification and `actions/cache@v4` wiring:

```yaml
- uses: seregonwar/FastCi@v0.1.0
  with:
    enable-cmake-launcher: 'true'   # sets CMAKE_C/CXX_COMPILER_LAUNCHER=fastci
    enable-rustc-wrapper: 'true'    # sets RUSTC_WRAPPER=fastci
    verify-inputs: sample           # fast | sample | strict
    # Optional shared Remote CAS (auto read-only on pull_request events):
    # remote-cache: ${{ vars.FASTCI_REMOTE_CACHE }}
    # remote-token: ${{ secrets.FASTCI_REMOTE_TOKEN }}
```

### One-Line CLI Installers

```bash
# Linux (x86_64 / aarch64) & macOS (arm64) — add --variant filc on Linux for memory-safe Fil-C
curl -fsSL https://raw.githubusercontent.com/seregonwar/FastCi/main/scripts/install.sh | sh
```

```powershell
# Windows (x86_64 MSVC + MASM64)
irm https://raw.githubusercontent.com/seregonwar/FastCi/main/scripts/install.ps1 | iex
```

See [docs/github-actions.md](docs/github-actions.md) and [docs/remote-cache.md](docs/remote-cache.md) for complete recipes, security isolation, and TLS deployment guides.

## Highlights

- **Strict C11 + Cross-Platform Assembly** (`-Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion` / MSVC `/W4 /WX`):
  - **Fil-C SaRCAsm** (`src/asm/x86_64.s`, `src/asm/aarch64.s`) — full memory safety (`FUGC_VERIFY=1`) with zero `-yolo-assembler` compromises.
  - **Native Win64 MASM64** (`src/asm/x86_64_win64.asm`, SEH `PROC FRAME`) & **Mach-O ARM64** (`src/asm/aarch64_darwin.s`).
  - Hardware kernels: 7-round **BLAKE3** SIMD (`SSE2`/`NEON`), 4x unrolled **CRC32C** (`32 B/iter`), 2x unrolled SIMD/SWAR **`find_byte`**, and 128-bit **`mix64`**.
- **Multi-Threaded HTTP/1.1 Keep-Alive Remote CAS for Ephemeral CI Runners**:
  - Share build artifacts & compiler-cache blobs across ephemeral GitHub Actions / GitLab CI / LocalCI runners via `file://` (NFS/SMB/shared volumes), connection-pooled native C11 **`http://`** sockets (POSIX + Winsock2 + `TCP_NODELAY`), or **`https://`** (TLS + `0600` Bearer token config).
  - Ships with a multi-threaded HTTP/1.1 Keep-Alive CAS server (`fastci remote-serve --port 8980 --dir /var/cache/fastci --workers 16 --max-mb 20480 --token ...`) with `/healthz` and authenticated JSON `/metrics`.
  - **Mandatory local BLAKE3-256 verification** on every downloaded archive before committing locally, plus `--remote-read-only` (`FASTCI_REMOTE_READ_ONLY=1`) so untrusted pull requests can pull hits without poisoning the shared cache.
- **Hardened Cache Correctness (Statcache v2 `FCS2`, Globs & `critical_inputs`)**:
  - Tracks `(size, mtime_ns, ctime_ns, inode_id)` plus a hardware **CRC32C 12 KiB head/mid/tail content sample** to catch files mutated in-place while preserving both size and `mtime`.
  - Pure C11 glob matching (`*`, `?`, `**`) and `!exclusion` rules in `inputs` and `critical_inputs`, plus per-job `toolchain_cmd` fingerprinting and cached real compiler version detection (`rustc -vV`, `zig version`, `cl` banner, `--version`) resilient to `rustup`/`xcrun` shims.
  - Bounded `@file.rsp` response-file expansion in `fastci wrap` for large CMake/Ninja/MSVC/Rust builds while preserving original unexpanded `argv` for Windows 32 KiB command-line safety.
  - Configurable verification modes (`--verify-inputs fast|sample|strict` or `FASTCI_VERIFY_INPUTS`) and per-job `"critical_inputs"` that always enforce full BLAKE3-256 verification.
- **Built to Slash Windows CI Latency & Runner Costs (2x billed minutes) — Safely**:
  - **Zero-copy NTFS CAS**: `CreateHardLinkA` staging + `MoveFileExA` restore + `CopyFileA` kernel copy + `FILE_FLAG_SEQUENTIAL_SCAN`.
  - **Direct-spawn shell bypass**: skips `cmd.exe /d /c` & `/bin/sh -c` for metachar-free commands (with `CREATE_NO_WINDOW` and automatic fallback for `.cmd`/`.bat` shims).
  - **Opt-in Defender Exclusion Policy**: `fastci emit-gha` keeps Windows Defender active by default (`--unsafe-win-defender-exclude` is explicitly opt-in and always gated by `github.event_name != 'pull_request'` so untrusted PR code is never excluded).
  - **Runner cost telemetry**: JSON/Markdown reports track `1x` Linux / `2x` Windows / `10x` macOS billed ms saved, statcache tamper detections, and Remote CAS hit/upload volume.
- **Multi-Language Dependency Scanning & Direct Compiler Integration (10 Language Families)**:
  - Drop-in compiler launcher: `CMAKE_C_COMPILER_LAUNCHER=fastci` (GCC, Clang, MSVC `cl.exe` with `/showIncludes` replay) and `RUSTC_WRAPPER=fastci` (Cargo multi-artifact `.rlib`/`.rmeta`/`.d` + `--json=artifacts` stderr replay), plus `fastci wrap` for Zig, Swift, and `esbuild`.
  - SIMD-accelerated `fastci deps` & manifest `"scan_deps"` across **C/C++/ObjC/CUDA, Assembly (GAS/NASM/MASM), Rust, Go, Zig, Python, JS/TS/JSX/TSX, Java/Kotlin, C#/.NET, and Swift**.
  - `fastci init` auto-detects polyglot repositories across 9 ecosystems (`CMake`, `Cargo`, `Go`, `Zig`, `Python`, `Node/TS`, `Maven/Gradle`, `.NET`, `Swift`) and generates a valid `fastci.json`.
- **Production Diagnostics, Fuzzing & Security Hardening**:
  - `fastci doctor [--json]` checks host hardware/SIMD capabilities, local CAS health, detected toolchains, and Remote CAS reachability + RTT.
  - 4 continuous libFuzzer targets (`fuzz/fuzz_manifest.c`, `fuzz/fuzz_statcache.c`, `fuzz/fuzz_dep_scan.c`, `fuzz/fuzz_http_route.c`) and a documented [SECURITY.md](SECURITY.md) threat model.
- **Zero-dependency C libraries**:
  - **[sJson](https://github.com/seregonwar/sJson)**: Arena-backed JSON parser & serializer for manifests, CAS metadata, and reports.
  - **[slibz](https://github.com/seregonwar/slibz)**: High-throughput multi-threaded `.slz` artifact archiver (LZ4 + dedup) backing the BLAKE3-verified CAS.

## Benchmarks

FastCi continuously benchmarks both low-level kernels and **real-world compilation workloads** (CMake + Ninja vs `ccache`, Cargo vs `sccache`, and Java / Gradle vs Gradle `--build-cache` across Cold, Incremental, and Clean Cache-Restored runs, asserting deterministic output checksums on every variant):

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-dark.svg">
  <img alt="FastCi warm DAG latency and hardware CRC32C kernel throughput across recent commits on main" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-light.svg">
</picture>

See [docs/benchmarks.md](docs/benchmarks.md) for methodology, comparative real-world build results, Windows runner optimizations, and local reproduction commands.

## Multi-Language Support Matrix

| Language / Ecosystem | SIMD Dep Scanner (`fastci deps` / `scan_deps`) | Compiler Cache (`fastci wrap`) | Auto-Init (`fastci init`) |
|---|---|---|---|
| **C / C++ / ObjC / CUDA** | `#include` (comments stripped, cycle-safe) | `gcc`, `clang`, `cl.exe` (`/Fo`, `-o`) | `CMakeLists.txt` |
| **Assembly (GAS / NASM / MASM)** | `.include`, `%include`, `INCLUDE` | `gcc`/`clang` `.s`/`.S` | via CMake |
| **Rust** | `mod`, `include!`, `include_str!`, `include_bytes!` | `rustc` & `RUSTC_WRAPPER` (`--extern` statcache) | `Cargo.toml` |
| **Go** | Package siblings, local imports, `//go:embed` | DAG + CAS + statcache | `go.mod` |
| **Zig** | `@import`, `@embedFile` | `zig cc`/`c++`, `zig build-obj/lib/exe` | `build.zig` |
| **Python** | `import`, `from ... import` (incl. relative) | DAG + CAS + statcache | `pyproject.toml` / `requirements.txt` |
| **JavaScript / TypeScript** | `import`, `export ... from`, `require(...)` | `esbuild --outfile=` | `package.json` |
| **Java / Kotlin** | `import` (recursive source roots) | DAG + CAS + statcache | `pom.xml` / `build.gradle(.kts)` |
| **C# / .NET** | `using` + project sibling sources | DAG + CAS + statcache | `*.sln` / `*.csproj` |
| **Swift** | `import` + module sibling sources | `swiftc` | `Package.swift` |

## Quick Start

```bash
git clone --recursive https://github.com/seregonwar/FastCi.git
cd FastCi
```

### Build with Fil-C (Linux x86_64 / aarch64)

```bash
CC=/path/to/filc/build/bin/clang \
cmake -S . -B build-filc -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_ASM_COMPILER=/path/to/filc/build/bin/clang
cmake --build build-filc -j
ctest --test-dir build-filc --output-on-failure
```

### Build with Native Toolchain (Linux / macOS / Windows MSVC + MASM64)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFASTCI_ASM=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

## CLI Usage

```bash
# Auto-detect project ecosystem(s) and generate a FastCi pipeline
fastci init

# Run DAG pipeline with CAS, statcache v2 verification, Remote CAS & cost telemetry
fastci run fastci.json --verify-inputs sample \
  --remote-cache http://cache.internal:8080 --remote-token "$FASTCI_REMOTE_TOKEN" \
  --trace trace.json --report report.json --summary summary.md
fastci validate fastci.json
fastci plan fastci.json

# Start built-in multi-threaded HTTP/1.1 Keep-Alive Remote CAS server
fastci remote-serve --host 0.0.0.0 --port 8980 --dir /var/cache/fastci --workers 16 --max-mb 20480 --token "$FASTCI_REMOTE_TOKEN"

# Verify host SIMD kernels, local CAS, toolchains & Remote CAS latency
fastci doctor --json

# Direct compiler launcher integration (CMake+Ninja, Cargo, Zig, Swift, esbuild)
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER_LAUNCHER=fastci
RUSTC_WRAPPER=fastci cargo build --release
fastci wrap --cache-dir .fastci/cas -- cc -O2 -Iinclude -c src/core/arena.c -o arena.o

# Multi-language SIMD dependency scanner
fastci deps --lang auto -I include --json src/main.c

# Fast hashing, slibz archiving, CAS management, GHA workflow generation & benchmarks
fastci hash src/core/hash.c
fastci pack headers.slz include --codec lz4
fastci unpack headers.slz out_dir
fastci cache stats --cache-dir .fastci/cas
fastci cache gc --cache-dir .fastci/cas --max-mb 1024
# Note: Windows Defender exclusion is OFF by default; pass --unsafe-win-defender-exclude
# ONLY for trusted non-PR workflows (always guarded by github.event_name != 'pull_request').
fastci emit-gha -f fastci.json -o .github/workflows/pipeline.yml
fastci bench --iters 12 --json
fastci version
```

## Support & Donations

If FastCi saves you CI minutes or Windows runner costs, you can support ongoing development:

- **Ko-fi**: [ko-fi.com/seregon](https://ko-fi.com/seregon)
- **PayPal**: [paypal.me/seregonwar](https://paypal.me/seregonwar)
- **More options**: [seregonwar.com/donations](https://www.seregonwar.com/donations)

## Licensing

FastCi is dual-licensed:

- **Open Source**: GNU General Public License v3.0 (`GPL-3.0-only`) — see [`LICENSE`](LICENSE).
- **Commercial**: `LicenseRef-FastCi-Commercial` — see [`LICENSE-COMMERCIAL.md`](LICENSE-COMMERCIAL.md).

Copyright (c) 2026 Seregon.
