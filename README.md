# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`cbbeefe`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,500** (26x) | **18,473** (19x) | **1,048** (1.9x) MB/s | 381 MB/s | 143.6 -> **1.9 us** (74x) | 99.3 -> **8.6 ms** (**12x**) | 1x | 23.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,325** (24x) | **8,030** (8.0x) | **738** (1.19x) MB/s | 311 MB/s | 157.6 -> **1.3 us** (119x) | 152.3 -> **12.8 ms** (**12x**) | 1x | 54.1 MiB |
| **Linux x64 (GCC)** | ASM | **6,930** (20x) | **36,164** (13x) | **1,186** (2.1x) MB/s | 1,794 MB/s | 43.9 -> **1.5 us** (29x) | 20.9 -> **2.8 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,465** (47x) | **12,644** (4.3x) | **875** (1.23x) MB/s | 2,377 MB/s | 44.6 -> **0.7 us** (67x) | 20.6 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,486** (23x) | **17,241** (5.8x) | **1,242** (1.8x) MB/s | 1,786 MB/s | 50.3 -> **1.1 us** (44x) | 76.3 -> **5.3 ms** (**14x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,004** (21x) | **45,249** (14x) | **1,465** (2.0x) MB/s | 576 MB/s | 58.0 -> **3.8 us** (15x) | 481.0 -> **28.6 ms** (**17x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.6ms -> 8.6ms
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 30.7x -> 23.2x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,004 MB/s**, SSE2 `find_byte` **45,249 MB/s**, statcache **58.0 -> 3.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **481.0 ms** to **28.6 ms** (**16.9x faster**, saving **904.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 483 ms | 131 ms | 475 ms | `ccache`: 130 ms | **150 ms** (3.2x) | **2.6 ms** (184x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 183 ms | 65 ms | 183 ms | `sccache`: n/a | **72 ms** (2.5x) | **4.5 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5089 ms | 4995 ms | 5089 ms | Gradle `--build-cache`: 4648 ms | — | **2.4 ms** (2156x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 392 ms | 143 ms | 398 ms | `ccache`: 139 ms | **169 ms** (2.4x) | **3.6 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 243 ms | 106 ms | 237 ms | `sccache`: n/a | **79 ms** (3.0x) | **4.5 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5209 ms | 5016 ms | 5209 ms | Gradle `--build-cache`: 4611 ms | — | **3.8 ms** (1360x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 557 ms | 178 ms | 565 ms | `ccache`: 182 ms | **166 ms** (3.4x) | **1.2 ms** (463x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 221 ms | 85 ms | 224 ms | `sccache`: 209 ms | **63 ms** (3.6x) | **2.5 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5686 ms | 5294 ms | 5686 ms | Gradle `--build-cache`: 4999 ms | — | **1.7 ms** (3364x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 142 ms | 378 ms | `ccache`: 139 ms | **128 ms** (2.9x) | **1.0 ms** (390x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 103 ms | 233 ms | `sccache`: 213 ms | **55 ms** (4.3x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5058 ms | 4926 ms | 5058 ms | Gradle `--build-cache`: 4536 ms | — | **1.1 ms** (4516x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 431 ms | 161 ms | 429 ms | `ccache`: 193 ms | **158 ms** (2.7x) | **1.4 ms** (313x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 318 ms | 133 ms | 329 ms | `sccache`: 346 ms | **201 ms** (1.6x) | **2.1 ms** (157x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2972 ms | 3208 ms | 2972 ms | Gradle `--build-cache`: 3057 ms | — | **2.3 ms** (1292x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1674 ms | 421 ms | 1894 ms | `ccache`: 452 ms | **1796 ms** (1.05x) | **5.6 ms** (337x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 430 ms | 196 ms | 727 ms | `sccache`: n/a | **219 ms** (3.3x) | **6.0 ms** (122x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6505 ms | 6402 ms | 6505 ms | Gradle `--build-cache`: 6076 ms | — | **10.0 ms** (649x) |

Total archived runs in [`history.json`](history.json): **20**.
