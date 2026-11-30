# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`7668e3a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,190** (25x) | **23,534** (19x) | 686 MB/s | 491 MB/s | 167.8 -> **0.9 us** (180x) | 72.2 -> **5.6 ms** (**13x**) | 1x | 23.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,170** (24x) | **7,425** (7.3x) | 363 MB/s | 294 MB/s | 283.8 -> **1.2 us** (227x) | 147.7 -> **12.3 ms** (**12x**) | 1x | 53.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,613** (20x) | **56,298** (15x) | 415 MB/s | 1,565 MB/s | 94.3 -> **1.1 us** (88x) | 49.5 -> **3.6 ms** (**14x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,880** (48x) | **12,627** (4.0x) | 365 MB/s | 2,226 MB/s | 102.3 -> **0.7 us** (151x) | 26.6 -> **2.0 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,568** (23x) | **13,730** (5.5x) | 325 MB/s | 1,312 MB/s | 134.0 -> **1.0 us** (129x) | 34.3 -> **6.3 ms** (**5.4x**) | 10x | 2.3 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,129** (21x) | **32,086** (22x) | 501 MB/s | 468 MB/s | 128.9 -> **5.0 us** (26x) | 368.0 -> **44.8 ms** (**8.2x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.3ms -> 6.3ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 27.7ms -> 44.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,129 MB/s**, SSE2 `find_byte` **32,086 MB/s**, statcache **128.9 -> 5.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **368.0 ms** to **44.8 ms** (**8.2x faster**, saving **646.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 697 ms | 111 ms | 361 ms | `ccache`: 112 ms | **120 ms** (3.0x) | **1.7 ms** (216x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 161 ms | 58 ms | 157 ms | `sccache`: n/a | **64 ms** (2.5x) | **3.9 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4407 ms | 4073 ms | 4407 ms | Gradle `--build-cache`: 4038 ms | — | **2.1 ms** (2119x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 506 ms | 187 ms | 420 ms | `ccache`: 128 ms | **161 ms** (2.6x) | **3.4 ms** (123x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 229 ms | 102 ms | 225 ms | `sccache`: n/a | **76 ms** (3.0x) | **4.8 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4918 ms | 4789 ms | 4918 ms | Gradle `--build-cache`: 4528 ms | — | **3.6 ms** (1370x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 475 ms | 182 ms | 441 ms | `ccache`: 196 ms | **173 ms** (2.6x) | **1.1 ms** (401x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 269 ms | 117 ms | 264 ms | `sccache`: 286 ms | **93 ms** (2.8x) | **3.7 ms** (72x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5075 ms | 4901 ms | 5075 ms | Gradle `--build-cache`: 4310 ms | — | **2.0 ms** (2550x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 377 ms | 138 ms | 381 ms | `ccache`: 130 ms | **121 ms** (3.2x) | **0.9 ms** (409x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 101 ms | 225 ms | `sccache`: 198 ms | **54 ms** (4.1x) | **2.2 ms** (103x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4840 ms | 4866 ms | 4840 ms | Gradle `--build-cache`: 4464 ms | — | **1.1 ms** (4246x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 846 ms | 198 ms | 753 ms | `ccache`: 415 ms | **228 ms** (3.3x) | **2.4 ms** (313x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 811 ms | 442 ms | 1760 ms | `sccache`: 628 ms | **289 ms** (6.1x) | **3.0 ms** (577x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6718 ms | 7695 ms | 6718 ms | Gradle `--build-cache`: 7927 ms | — | **7.7 ms** (877x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2246 ms | 293 ms | 2239 ms | `ccache`: 422 ms | **407 ms** (5.5x) | **9.2 ms** (244x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 513 ms | 232 ms | 516 ms | `sccache`: n/a | **218 ms** (2.4x) | **10.3 ms** (50x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8287 ms | 8152 ms | 8287 ms | Gradle `--build-cache`: 7474 ms | — | **15.8 ms** (524x) |

Total archived runs in [`history.json`](history.json): **5**.
