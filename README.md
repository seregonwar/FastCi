# FastCi

[![ci](https://github.com/seregonwar/FastCi/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/seregonwar/FastCi/actions/workflows/ci.yml)
[![bench](https://github.com/seregonwar/FastCi/actions/workflows/bench.yml/badge.svg?branch=main)](https://github.com/seregonwar/FastCi/actions/workflows/bench.yml)
[![Fil-C 12-job DAG](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Ffilc-dag.json)](docs/benchmarks.md)
[![Windows MASM64 DAG](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fwindows-dag.json)](docs/benchmarks.md)
[![CRC32C HW](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Fcrc32c.json)](docs/benchmarks.md)
[![Peak RSS](https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fseregonwar%2FFastCi%2Fbench-data%2Fbadges%2Frss.json)](docs/benchmarks.md)
[![License: GPLv3 / Commercial](https://img.shields.io/badge/license-GPLv3%20%7C%20Commercial-blue)](LICENSE)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20Seregon-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/seregon)
[![PayPal](https://img.shields.io/badge/PayPal-Donate-00457C?logo=paypal&logoColor=white)](https://paypal.me/seregonwar)

**Hardened, ultra-fast, low-resource CI/CD pipeline engine and multi-language build cache in strict C11 + Assembly.**  
Compiled with **Fil-C** (**InvisiCaps + FUGC + SaRCAsm**) for memory-safe C + Assembly on Linux (`x86_64`, `aarch64`) and native toolchains on macOS (`arm64`) and Windows (`x86_64` MSVC + **MASM64**).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-dark.svg">
  <img alt="FastCi cross-platform 12-job DAG cold vs warm latency and hardware ASM kernel throughput across Linux Fil-C, Linux GCC, macOS ARM64, and Windows MSVC+MASM64" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-light.svg">
</picture>

<sub>Redrawn automatically on every push to `main` across all 6 GitHub-hosted targets (`bench-data` branch — zero bot commits on `main`): [methodology & full tables](docs/benchmarks.md).</sub>

## Highlights

- **Strict C11 + Cross-Platform Assembly** (`-Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion` / MSVC `/W4 /WX`):
  - **Fil-C SaRCAsm** (`src/asm/x86_64.s`, `src/asm/aarch64.s`) — full memory safety (`FUGC_VERIFY=1`) with zero `-yolo-assembler` compromises.
  - **Native Win64 MASM64** (`src/asm/x86_64_win64.asm`, SEH `PROC FRAME`) & **Mach-O ARM64** (`src/asm/aarch64_darwin.s`).
  - Hardware kernels: 7-round **BLAKE3** SIMD (`SSE2`/`NEON`), 4x unrolled **CRC32C** (`32 B/iter`), 2x unrolled SIMD/SWAR **`find_byte`**, and 128-bit **`mix64`**.
- **Built to Slash Windows CI Latency & Runner Costs (2x billed minutes)**:
  - **Persistent `statcache.bin`** (CRC32C-verified binary `mtime_ns + size -> BLAKE3` index) eliminates redundant full-file hashing across runs.
  - **Zero-copy NTFS CAS**: `CreateHardLinkA` staging + `MoveFileExA` restore (no write-through flush stalls) + `CopyFileA` kernel copy + `FILE_FLAG_SEQUENTIAL_SCAN`.
  - **Direct-spawn shell bypass**: skips `cmd.exe /d /c` & `/bin/sh -c` for metachar-free commands (with `CREATE_NO_WINDOW` and automatic fallback for `.cmd`/`.bat` shims).
  - **Runner cost telemetry & Defender optimization**: JSON/Markdown reports track `1x` Linux / `2x` Windows / `10x` macOS billed ms saved, and `fastci emit-gha` injects an automatic Windows Defender workspace exclusion step.
- **Multi-Language Dependency Scanning & Build Caching (10 Language Families)**:
  - SIMD-accelerated `fastci deps` & manifest `"scan_deps"` across **C/C++/ObjC/CUDA, Assembly (GAS/NASM/MASM), Rust, Go, Zig, Python, JS/TS/JSX/TSX, Java/Kotlin, C#/.NET, and Swift**.
  - Generalized compiler cache `fastci wrap` (alias `fastci cc`): caches **GCC, Clang, MSVC (`cl.exe`), Rust (`rustc` + Cargo `RUSTC_WRAPPER` with `--extern` statcache), Zig (`zig cc`/`c++`/`build-*`), Swift (`swiftc`), and JS/TS (`esbuild`)**.
  - `fastci init` auto-detects polyglot repositories across 9 ecosystems (`CMake`, `Cargo`, `Go`, `Zig`, `Python`, `Node/TS`, `Maven/Gradle`, `.NET`, `Swift`) and generates a valid `fastci.json`.
- **Zero-dependency C libraries**:
  - **[sJson](https://github.com/seregonwar/sJson)**: Arena-backed JSON parser & serializer for manifests, CAS metadata, and reports.
  - **[slibz](https://github.com/seregonwar/slibz)**: High-throughput multi-threaded `.slz` artifact archiver (LZ4 + dedup) backing the BLAKE3-verified CAS.

## Benchmarks

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-dark.svg">
  <img alt="FastCi warm DAG latency and hardware CRC32C kernel throughput across recent commits on main" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-light.svg">
</picture>

See [docs/benchmarks.md](docs/benchmarks.md) for how each platform is measured, how Windows runner bottlenecks are eliminated, and how to reproduce locally.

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

# Run DAG pipeline with CAS, persistent statcache, direct-spawn & cost telemetry
fastci run fastci.json --trace trace.json --report report.json --summary summary.md
fastci validate fastci.json
fastci plan fastci.json

# Multi-language compiler cache (C/C++/MSVC, Rust/RUSTC_WRAPPER, Zig, Swift, esbuild)
fastci wrap --cache-dir .fastci/cas -- cc -O2 -Iinclude -c src/core/arena.c -o arena.o
RUSTC_WRAPPER=fastci cargo build --release

# Multi-language SIMD dependency scanner
fastci deps --lang auto -I include --json src/main.c

# Fast hashing, slibz archiving, CAS management, GHA workflow generation & benchmarks
fastci hash src/core/hash.c
fastci pack headers.slz include --codec lz4
fastci unpack headers.slz out_dir
fastci cache stats --cache-dir .fastci/cas
fastci cache gc --cache-dir .fastci/cas --max-mb 1024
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
