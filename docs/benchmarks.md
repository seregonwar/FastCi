# FastCi Benchmarks

[FastCi](../README.md) > Benchmarks

FastCi runs continuous cross-platform benchmarks on every push to `main` via
[`.github/workflows/bench.yml`](../.github/workflows/bench.yml), publishing live light/dark SVG
charts, Shields.io endpoint badges, and full run history to the orphan
[`bench-data`](https://github.com/seregonwar/FastCi/tree/bench-data) branch (so `main` stays
free of bot commits).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/real-builds-dark.svg">
  <img alt="FastCi real-world comparative build benchmarks: CMake+Ninja vs ccache/sccache/FastCi, Cargo vs sccache/FastCi, and Java/Gradle vs FastCi across Linux, Windows, and macOS" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/real-builds-light.svg">
</picture>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-dark.svg">
  <img alt="FastCi cross-platform 12-job DAG cold vs warm latency and hardware ASM kernel throughput across Linux Fil-C, Linux GCC, macOS ARM64, and Windows MSVC+MASM64" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/hero-light.svg">
</picture>

## Real-World Open-Source Builds (Bit-for-Bit Parity)

Run via [`.github/workflows/real-world-bench.yml`](../.github/workflows/real-world-bench.yml) and
[`benchmarks/real_world_bench.py`](../benchmarks/real_world_bench.py) on `ubuntu-24.04` (4 vCPU,
GCC 13.3.0, `ccache 4.9.1`, `sccache 0.7.7`, commit `859f3da`). Every generated `.o` file and final
executable (`vmlinux`, `sqlite3`, `zstd`, `curl`) is SHA-256 checked against the uncached `gcc`
baseline on both cold and warm runs:

| Project | TUs (`.o`) | Tool | Cold (s) | Cold vs Baseline | Warm (s) | Warm Speedup | Bit-for-Bit Parity (Cold / Warm) |
| --- | ---: | --- | ---: | ---: | ---: | ---: | --- |
| **Linux kernel 6.12.6** (`allnoconfig`, `vmlinux`) | 872 | `baseline (gcc)` | 94.17s | ref | — | 1.0x | reference SHA-256 |
| Linux kernel 6.12.6 (`allnoconfig`, `vmlinux`) | 872 | **`fastci`** | **98.55s** | **+4.7%** | **10.35s** | **9.1x** | **EXACT / EXACT** |
| Linux kernel 6.12.6 (`allnoconfig`, `vmlinux`) | 872 | `ccache 4.9.1` | 132.07s | +40.2% | 8.74s | 10.8x | EXACT / EXACT |
| Linux kernel 6.12.6 (`allnoconfig`, `vmlinux`) | 872 | `sccache 0.7.7` | — | — | — | — | `error` (exit 2) |
| **SQLite 3.47.2** (`sqlite3`) | 2 | `baseline (gcc)` | 21.62s | ref | — | 1.0x | reference SHA-256 |
| SQLite 3.47.2 (`sqlite3`) | 2 | **`fastci`** | **21.57s** | **-0.3%** | **0.03s** | **826.5x** | **EXACT / EXACT** |
| SQLite 3.47.2 (`sqlite3`) | 2 | `ccache 4.9.1` | 21.80s | +0.8% | 0.03s | 729.1x | EXACT / EXACT |
| SQLite 3.47.2 (`sqlite3`) | 2 | `sccache 0.7.7` | 21.94s | +1.5% | 0.04s | 607.3x | EXACT / EXACT |
| **zstd 1.5.6** (`zstd`) | 74 | `baseline (gcc)` | 25.63s | ref | — | 1.0x | reference SHA-256 |
| zstd 1.5.6 (`zstd`) | 74 | **`fastci`** | **25.81s** | **+0.7%** | **0.61s** | **42.0x** | **EXACT / EXACT** |
| zstd 1.5.6 (`zstd`) | 74 | `ccache 4.9.1` | 25.64s | +0.0% | 0.69s | 36.9x | EXACT / EXACT |
| zstd 1.5.6 (`zstd`) | 74 | `sccache 0.7.7` | 25.82s | +0.8% | 0.87s | 29.5x | EXACT / EXACT |
| **curl 8.11.1** (`curl`) | 215 | `baseline (gcc)` | 6.94s | ref | — | 1.0x | reference SHA-256 |
| curl 8.11.1 (`curl`) | 215 | **`fastci`** | **7.24s** | **+4.4%** | **0.56s** | **12.4x** | **EXACT / EXACT** |
| curl 8.11.1 (`curl`) | 215 | `ccache 4.9.1` | 8.97s | +29.2% | 0.35s | 19.7x | EXACT / EXACT |
| curl 8.11.1 (`curl`) | 215 | `sccache 0.7.7` | 9.40s | +35.4% | 0.51s | 13.6x | EXACT / EXACT |

Reproduce locally:

```sh
python3 benchmarks/real_world_bench.py --fastci ./build/fastci --projects sqlite,zstd,curl,linux
```

## Continuous benchmarks

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-dark.svg">
  <img alt="FastCi warm DAG latency and hardware CRC32C kernel throughput across recent commits on main" src="https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/svg/trend-light.svg">
</picture>

### Targets measured in parallel

| Target | Runner | Toolchain & Runtime | Assembly Kernels | Runner Billing Weight |
|---|---|---|---|---:|
| `linux-x86_64-filc` | `ubuntu-24.04` | **Fil-C v0.687** (`libpizlo.so`, memory-safe C) | SaRCAsm ELF x86_64 (SSE2 / SSE4.2) | 1x |
| `linux-aarch64-filc` | `ubuntu-24.04-arm` | **Fil-C v0.687** (`libpizlo.so`, memory-safe C) | SaRCAsm ELF ARM64 (NEON / ARMv8 CRC32) | 1x |
| `linux-x86_64-gcc` | `ubuntu-24.04` | GCC Release | Native ELF x86_64 (SSE2 / SSE4.2, unrolled) | 1x |
| `linux-aarch64-gcc` | `ubuntu-24.04-arm` | GCC Release | Native ELF ARM64 (NEON / ARMv8 CRC32) | 1x |
| `macos-arm64-clang` | `macos-latest` | Apple Clang Release | Native Mach-O ARM64 (NEON / ARMv8 CRC32) | 10x |
| `windows-x64-msvc` | `windows-latest` | MSVC Release (`/O2 /W4 /WX`) | Native **MASM64 (`ml64.exe`)** SSE2 / SSE4.2 | 2x |

### What is measured

1. **Hardware Assembly vs Portable C17 microbenchmarks** (`fastci bench --iters 12 --json`):
   - **BLAKE3-7R** compression rounds (`fci_asm_blake3_rounds` SSE2 / NEON / MASM64 vs C17)
   - **CRC32C** hardware checksum (`fci_asm_crc32c_hw` 4x unrolled 32 B/iter vs C17 table)
   - **SIMD byte scanner** (`fci_asm_find_byte` 2x unrolled 32 B/iter SSE2 / 16 B/iter ARM64 SWAR vs C17)
   - **128-bit Mix64** action-key mixer (`fci_asm_mix64`)
   - **`sJson`** manifest parse latency (`us/manifest`)
   - **`slibz` `.slz`** LZ4 archive pack & parallel unpack throughput (`MB/s`)
   - **Multi-language SIMD dependency scanner** (`dep_scan_mbps`)
   - **Persistent `statcache.bin`** cold BLAKE3 vs hot `(mtime_ns, size)` lookup latency (`us/file`)
   - **End-to-end CAS** 1 MiB hardlink-staged `put` and zero-copy move `get` (`ms`)
2. **Real-world 12-job multi-stage DAG pipeline** (`.github/bench/run.py`, best of 3 runs):
   - 8 parallel leaf shard jobs -> 3 mid-tier aggregation jobs -> 1 final bundle job over 24 source files.
   - Measures **Cold** (empty CAS + empty statcache) vs **Warm** (outputs deleted, restored via CAS + statcache + direct-spawn), along with Peak RSS and GitHub Actions billed-minute weighting (`1x` Linux, `2x` Windows, `10x` macOS).
3. **Real-world comparative build benchmarks** (`.github/bench/real_builds.py`, checksum-verified outputs):
   - **CMake + Ninja** (32-TU C11 static library + executable): Baseline vs `CMAKE_C_COMPILER_LAUNCHER=ccache` vs `CMAKE_C_COMPILER_LAUNCHER=sccache` vs `CMAKE_C_COMPILER_LAUNCHER=fastci` (plus `CMAKE_C_LINKER_LAUNCHER=fastci` on the native Linux GCC targets, so the link is cached too) vs FastCi DAG CAS restore across **Cold**, **1-file Incremental**, and **Clean Cache-Restored** runs.
   - **Cargo** (3-crate offline Rust workspace `core_math -> codec -> app_cli`, `--release`): Baseline vs `RUSTC_WRAPPER=sccache` vs `RUSTC_WRAPPER=fastci` vs FastCi DAG CAS restore across **Cold**, **1-file Incremental**, and **Clean Cache-Restored** runs.
   - **Java / Gradle** (2-module, 24-class offline Gradle project, `--no-daemon --offline`): Baseline Cold & Incremental vs Gradle local `--build-cache` clean restore vs FastCi DAG CAS restore (bypassing JVM startup on hit).
   - Every variant executes the produced binary or JAR and asserts its exact deterministic checksum so cache hits are verified for correctness, not just speed.
   - ccache and sccache are compiler-only for this workload (ccache explicitly does not support linking); FastCi also caches the link on the native Linux GCC targets, which is why its wrapper-restore bar includes the executable link.
   - After the timed configure, builds invoke Ninja directly (`ninja -C build`) for every variant, so the numbers measure compilation/cache work rather than an extra `cmake --build` process.

### Why Windows is dramatically faster with FastCi

Windows runners cost **2x** per minute compared to Linux and historically suffer from slow NTFS
metadata churn, Windows Defender real-time I/O scanning, heavy `cmd.exe` process spawn overhead, and
missing inline assembly under MSVC. FastCi directly eliminates each bottleneck:

| Bottleneck on Windows CI | FastCi Optimization |
|---|---|
| Missing inline ASM on MSVC x64 | Dedicated **Win64 MASM64** assembly (`src/asm/x86_64_win64.asm`, SEH `PROC FRAME`) with 4x unrolled `crc32` & 2x unrolled SSE2 `find_byte` |
| Repeated full-file hashing across runs | Persistent CRC32C-verified **`statcache.bin` v2 (`FCS2`)** (`size + mtime_ns + ctime_ns + inode_id` + optional 12 KiB CRC32C content sampling / strict `critical_inputs`) skips re-reading unchanged files safely |
| Slow NTFS copy + AV scan on CAS | Zero-copy **`CreateHardLinkA`** staging + **`MoveFileExA`** restore + `CopyFileA` kernel copy + `FILE_FLAG_SEQUENTIAL_SCAN` |
| `cmd.exe /d /c` overhead per job | **Direct-spawn shell bypass** (`CreateProcessA` with `CREATE_NO_WINDOW`) for metachar-free commands, with transparent `cmd.exe` fallback for `.cmd`/`.bat` shims |
| Real-time AV scanning on trusted runners | Explicitly **opt-in** via `fastci emit-gha --unsafe-win-defender-exclude`, always guarded by `github.event_name != 'pull_request'` so untrusted PR code is never excluded |
| Ephemeral CI runner cold caches | Shared **Remote CAS** (`file://`, native `http://`, `https://`, and `fastci remote-serve`) with local BLAKE3-256 verification and `--remote-read-only` for PR builds |

### Data & reproduction

- Live data, history, and dashboard live on [`bench-data`](https://github.com/seregonwar/FastCi/tree/bench-data)
  ([`latest.json`](https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/latest.json),
  [`history.json`](https://raw.githubusercontent.com/seregonwar/FastCi/bench-data/history.json)).
- Hosted runners experience natural VM jitter: `.github/bench/report.py stage` emits non-failing
  drift notices in the workflow summary rather than failing CI on runner noise.

To run the full benchmark suite (microbenchmarks + 12-job DAG + real-world CMake/Cargo/Gradle builds) locally on Linux or macOS:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFASTCI_ASM=ON
cmake --build build --parallel
python3 .github/bench/run.py --bin ./build/fastci --target local --label "Local" --real-builds --out out/local.json
python3 .github/bench/report.py merge out --out out/result.json
python3 .github/bench/report.py publish out/result.json --site out/site --preview
```
