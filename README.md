# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`f5ec4be`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,578** (26x) | **23,166** (19x) | **1,319** (1.8x) MB/s | 504 MB/s | 93.8 -> **9.8 us** (9.5x) | 81.9 -> **6.1 ms** (**13x**) | 1x | 21.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,323** (24x) | **7,529** (7.8x) | **735** (1.21x) MB/s | 312 MB/s | 174.7 -> **16.8 us** (10x) | 158.7 -> **13.6 ms** (**12x**) | 1x | 48.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,345** (20x) | **62,711** (17x) | **1,472** (2.0x) MB/s | 2,648 MB/s | 33.3 -> **4.2 us** (7.9x) | 17.0 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,563** (47x) | **12,679** (4.3x) | **878** (1.24x) MB/s | 2,176 MB/s | 51.3 -> **6.2 us** (8.3x) | 67.6 -> **2.2 ms** (**31x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,366** (26x) | **14,815** (5.5x) | **858** (1.21x) MB/s | 694 MB/s | 128.5 -> **44.9 us** (2.9x) | 34.0 -> **5.8 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,112** (21x) | **41,522** (12x) | **1,467** (2.0x) MB/s | 547 MB/s | 84.9 -> **31.5 us** (2.7x) | 422.8 -> **37.2 ms** (**11x**) | 2x | 5.4 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,112 MB/s**, SSE2 `find_byte` **41,522 MB/s**, statcache **84.9 -> 31.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **422.8 ms** to **37.2 ms** (**11.4x faster**, saving **771.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 868 ms | 98 ms | 350 ms | `ccache`: 100 ms | **232 ms** (1.5x) | **2.5 ms** (139x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 49 ms | 134 ms | `sccache`: n/a | **84 ms** (1.6x) | **3.3 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3777 ms | 4032 ms | 3777 ms | Gradle `--build-cache`: 3580 ms | — | **2.2 ms** (1732x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 403 ms | 146 ms | 395 ms | `ccache`: 147 ms | **316 ms** (1.25x) | **4.4 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 246 ms | 111 ms | 248 ms | `sccache`: n/a | **140 ms** (1.8x) | **5.1 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5390 ms | 5269 ms | 5390 ms | Gradle `--build-cache`: 4905 ms | — | **4.7 ms** (1147x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 351 ms | 103 ms | 348 ms | `ccache`: 105 ms | **111 ms** (3.1x) | **0.8 ms** (458x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 52 ms | 142 ms | `sccache`: 125 ms | **69 ms** (2.1x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4134 ms | 3817 ms | 4134 ms | Gradle `--build-cache`: 3700 ms | — | **0.8 ms** (5167x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 385 ms | 144 ms | 386 ms | `ccache`: 139 ms | **145 ms** (2.7x) | **1.1 ms** (341x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 107 ms | 239 ms | `sccache`: 212 ms | **94 ms** (2.6x) | **1.9 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5216 ms | 4980 ms | 5216 ms | Gradle `--build-cache`: 4677 ms | — | **1.2 ms** (4172x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 739 ms | 207 ms | 925 ms | `ccache`: 468 ms | **355 ms** (2.6x) | **2.3 ms** (409x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 485 ms | 184 ms | 751 ms | `sccache`: 643 ms | **411 ms** (1.8x) | **2.7 ms** (274x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6083 ms | 5998 ms | 6083 ms | Gradle `--build-cache`: 5283 ms | — | **3.6 ms** (1685x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1723 ms | 343 ms | 1675 ms | `ccache`: 382 ms | **1851 ms** (0.90x) | **7.5 ms** (222x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 439 ms | 199 ms | 449 ms | `sccache`: n/a | **267 ms** (1.7x) | **6.6 ms** (68x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6505 ms | 6272 ms | 6505 ms | Gradle `--build-cache`: 5843 ms | — | **11.2 ms** (580x) |

Total archived runs in [`history.json`](history.json): **60**.
