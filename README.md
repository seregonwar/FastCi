# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`98669f9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,931** (22x) | **13,869** (14x) | **1,056** (1.8x) MB/s | 310 MB/s | 183.2 -> **22.1 us** (8.3x) | 114.9 -> **9.9 ms** (**12x**) | 1x | 22.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,326** (25x) | **7,634** (7.6x) | **723** (1.16x) MB/s | 308 MB/s | 167.6 -> **13.5 us** (12x) | 167.3 -> **11.9 ms** (**14x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,386** (21x) | **61,623** (17x) | **1,477** (2.0x) MB/s | 2,734 MB/s | 32.8 -> **4.4 us** (7.5x) | 16.9 -> **1.4 ms** (**12x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,934** (48x) | **12,690** (4.0x) | **879** (1.24x) MB/s | 2,418 MB/s | 50.9 -> **6.2 us** (8.3x) | 30.6 -> **2.1 ms** (**14x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,458** (24x) | **16,260** (5.8x) | **1,184** (1.7x) MB/s | 1,485 MB/s | 55.8 -> **13.4 us** (4.2x) | 53.8 -> **4.5 ms** (**12x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,040** (21x) | **45,062** (13x) | **1,468** (2.0x) MB/s | 597 MB/s | 87.5 -> **33.1 us** (2.6x) | 396.7 -> **27.9 ms** (**14x**) | 2x | 5.7 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.3ms -> 9.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,040 MB/s**, SSE2 `find_byte` **45,062 MB/s**, statcache **87.5 -> 33.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **396.7 ms** to **27.9 ms** (**14.2x faster**, saving **737.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 794 ms | 170 ms | 568 ms | `ccache`: 176 ms | **394 ms** (1.44x) | **3.8 ms** (152x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 212 ms | 76 ms | 218 ms | `sccache`: n/a | **119 ms** (1.8x) | **4.6 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5813 ms | 5869 ms | 5813 ms | Gradle `--build-cache`: 5008 ms | — | **3.6 ms** (1615x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 411 ms | 140 ms | 383 ms | `ccache`: 137 ms | **288 ms** (1.33x) | **3.9 ms** (97x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 105 ms | 233 ms | `sccache`: n/a | **146 ms** (1.6x) | **4.7 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4995 ms | 5017 ms | 4995 ms | Gradle `--build-cache`: 4533 ms | — | **4.1 ms** (1230x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 114 ms | 363 ms | `ccache`: 111 ms | **118 ms** (3.1x) | **0.8 ms** (477x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 155 ms | 57 ms | 157 ms | `sccache`: 144 ms | **88 ms** (1.8x) | **1.7 ms** (94x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4299 ms | 4102 ms | 4299 ms | Gradle `--build-cache`: 3998 ms | — | **0.8 ms** (5058x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 386 ms | 142 ms | 393 ms | `ccache`: 142 ms | **145 ms** (2.7x) | **1.2 ms** (336x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 106 ms | 235 ms | `sccache`: 211 ms | **96 ms** (2.5x) | **1.9 ms** (124x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5162 ms | 5056 ms | 5162 ms | Gradle `--build-cache`: 4687 ms | — | **1.2 ms** (4266x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 598 ms | 140 ms | 649 ms | `ccache`: 300 ms | **393 ms** (1.7x) | **3.8 ms** (171x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 579 ms | 172 ms | 434 ms | `sccache`: 434 ms | **437 ms** (0.99x) | **2.8 ms** (155x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3944 ms | 4398 ms | 3944 ms | Gradle `--build-cache`: 6401 ms | — | **4.5 ms** (886x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1688 ms | 245 ms | 1685 ms | `ccache`: 310 ms | **1883 ms** (0.89x) | **7.0 ms** (240x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 404 ms | 265 ms | 619 ms | `sccache`: n/a | **266 ms** (2.3x) | **6.3 ms** (98x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6662 ms | 6283 ms | 6662 ms | Gradle `--build-cache`: 5873 ms | — | **11.2 ms** (597x) |

Total archived runs in [`history.json`](history.json): **88**.
