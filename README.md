# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9b1faa8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,614** (26x) | **22,645** (19x) | **1,292** (1.8x) MB/s | 478 MB/s | 90.4 -> **0.9 us** (102x) | 68.5 -> **6.2 ms** (**11x**) | 1x | 26.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,065** (23x) | **7,903** (7.9x) | **737** (1.21x) MB/s | 295 MB/s | 154.3 -> **1.4 us** (110x) | 146.9 -> **12.6 ms** (**12x**) | 1x | 54.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,351** (21x) | **64,076** (17x) | **1,461** (2.0x) MB/s | 2,758 MB/s | 29.3 -> **0.4 us** (70x) | 17.2 -> **1.3 ms** (**13x**) | 1x | 13.6 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,496** (47x) | **12,742** (4.3x) | **877** (1.24x) MB/s | 2,250 MB/s | 45.5 -> **0.7 us** (67x) | 26.3 -> **2.1 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,463** (25x) | **13,699** (8.7x) | **1,190** (1.7x) MB/s | 198 MB/s | 46.5 -> **0.9 us** (49x) | 38.8 -> **7.3 ms** (**5.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,681** (21x) | **63,224** (16x) | **1,429** (3.1x) MB/s | 780 MB/s | 51.6 -> **2.9 us** (18x) | 381.6 -> **35.7 ms** (**11x**) | 2x | 5.4 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,681 MB/s**, SSE2 `find_byte` **63,224 MB/s**, statcache **51.6 -> 2.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **381.6 ms** to **35.7 ms** (**10.7x faster**, saving **691.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 536 ms | 93 ms | 339 ms | `ccache`: 96 ms | **224 ms** (1.5x) | **2.0 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 143 ms | 50 ms | 135 ms | `sccache`: n/a | **60 ms** (2.3x) | **3.2 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4209 ms | 4032 ms | 4209 ms | Gradle `--build-cache`: 3597 ms | — | **2.2 ms** (1879x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 388 ms | 143 ms | 382 ms | `ccache`: 133 ms | **301 ms** (1.27x) | **3.5 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 240 ms | 106 ms | 238 ms | `sccache`: n/a | **77 ms** (3.1x) | **4.4 ms** (55x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5016 ms | 4907 ms | 5016 ms | Gradle `--build-cache`: 4609 ms | — | **3.9 ms** (1299x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 110 ms | 357 ms | `ccache`: 109 ms | **118 ms** (3.0x) | **0.7 ms** (540x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 153 ms | 57 ms | 151 ms | `sccache`: 129 ms | **50 ms** (3.0x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4014 ms | 3952 ms | 4014 ms | Gradle `--build-cache`: 3684 ms | — | **0.8 ms** (5281x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 529 ms | 147 ms | 585 ms | `ccache`: 138 ms | **147 ms** (4.0x) | **0.9 ms** (616x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 104 ms | 237 ms | `sccache`: 205 ms | **55 ms** (4.3x) | **1.8 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5277 ms | 5086 ms | 5277 ms | Gradle `--build-cache`: 4828 ms | — | **1.3 ms** (4188x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 753 ms | 171 ms | 752 ms | `ccache`: 337 ms | **346 ms** (2.2x) | **1.5 ms** (515x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 540 ms | 178 ms | 439 ms | `sccache`: 690 ms | **183 ms** (2.4x) | **2.6 ms** (166x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4264 ms | 4300 ms | 4264 ms | Gradle `--build-cache`: 4055 ms | — | **2.5 ms** (1679x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1289 ms | 191 ms | 1329 ms | `ccache`: 255 ms | **1444 ms** (0.92x) | **4.4 ms** (302x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 369 ms | 169 ms | 371 ms | `sccache`: n/a | **139 ms** (2.7x) | **4.6 ms** (81x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5094 ms | 4953 ms | 5094 ms | Gradle `--build-cache`: 4573 ms | — | **7.5 ms** (681x) |

Total archived runs in [`history.json`](history.json): **51**.
