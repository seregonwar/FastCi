# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1ead7b3`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,937** (21x) | **13,889** (14x) | **1,035** (1.8x) MB/s | 338 MB/s | 167.5 -> **20.2 us** (8.3x) | 105.1 -> **11.0 ms** (**9.6x**) | 1x | 22.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,404** (24x) | **7,940** (8.2x) | **738** (1.28x) MB/s | 311 MB/s | 178.9 -> **15.2 us** (12x) | 156.4 -> **12.2 ms** (**13x**) | 1x | 56.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,437** (21x) | **61,586** (17x) | **1,479** (2.0x) MB/s | 2,664 MB/s | 33.5 -> **4.1 us** (8.1x) | 17.0 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,084** (46x) | **12,574** (4.3x) | **878** (1.24x) MB/s | 2,103 MB/s | 51.5 -> **6.2 us** (8.3x) | 28.1 -> **2.3 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,282** (29x) | **5,602** (3.1x) | **1,083** (1.5x) MB/s | 742 MB/s | 60.0 -> **14.9 us** (4.0x) | 54.5 -> **8.6 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,167** (21x) | **43,828** (13x) | **1,460** (2.0x) MB/s | 552 MB/s | 83.6 -> **28.8 us** (2.9x) | 389.6 -> **27.1 ms** (**14x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 8.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,167 MB/s**, SSE2 `find_byte` **43,828 MB/s**, statcache **83.6 -> 28.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **389.6 ms** to **27.1 ms** (**14.3x faster**, saving **725.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 564 ms | 159 ms | 552 ms | `ccache`: 163 ms | **387 ms** (1.43x) | **3.3 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 205 ms | 75 ms | 204 ms | `sccache`: n/a | **113 ms** (1.8x) | **4.6 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5631 ms | 5492 ms | 5631 ms | Gradle `--build-cache`: 4936 ms | — | **3.5 ms** (1609x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 372 ms | 138 ms | 364 ms | `ccache`: 136 ms | **297 ms** (1.22x) | **4.5 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 239 ms | 105 ms | 237 ms | `sccache`: n/a | **120 ms** (2.0x) | **5.0 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5035 ms | 5046 ms | 5035 ms | Gradle `--build-cache`: 4665 ms | — | **4.3 ms** (1182x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 108 ms | 356 ms | `ccache`: 108 ms | **117 ms** (3.0x) | **0.8 ms** (445x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 149 ms | 55 ms | 147 ms | `sccache`: 127 ms | **71 ms** (2.1x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4286 ms | 3809 ms | 4286 ms | Gradle `--build-cache`: 3516 ms | — | **0.8 ms** (5042x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 420 ms | 153 ms | 418 ms | `ccache`: 146 ms | **149 ms** (2.8x) | **1.1 ms** (370x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 258 ms | 114 ms | 252 ms | `sccache`: 212 ms | **96 ms** (2.6x) | **1.9 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5651 ms | 5409 ms | 5651 ms | Gradle `--build-cache`: 5090 ms | — | **1.2 ms** (4670x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 911 ms | 205 ms | 1002 ms | `ccache`: 402 ms | **376 ms** (2.7x) | **2.2 ms** (449x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 853 ms | 240 ms | 591 ms | `sccache`: 614 ms | **320 ms** (1.8x) | **4.0 ms** (148x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8221 ms | 8275 ms | 8221 ms | Gradle `--build-cache`: 6514 ms | — | **6.0 ms** (1366x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1659 ms | 246 ms | 1659 ms | `ccache`: 597 ms | **1845 ms** (0.90x) | **7.5 ms** (221x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 407 ms | 191 ms | 578 ms | `sccache`: n/a | **266 ms** (2.2x) | **6.4 ms** (90x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6222 ms | 6012 ms | 6222 ms | Gradle `--build-cache`: 5656 ms | — | **11.0 ms** (564x) |

Total archived runs in [`history.json`](history.json): **64**.
