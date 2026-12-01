# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5ed64e5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,396** (26x) | **23,543** (20x) | **1,298** (1.8x) MB/s | 497 MB/s | 85.9 -> **0.9 us** (99x) | 78.4 -> **6.0 ms** (**13x**) | 1x | 20.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,274** (24x) | **7,690** (7.8x) | **739** (1.18x) MB/s | 290 MB/s | 160.7 -> **2.5 us** (65x) | 169.2 -> **12.9 ms** (**13x**) | 1x | 54.5 MiB |
| **Linux x64 (GCC)** | ASM | **8,958** (21x) | **45,000** (13x) | **1,535** (2.1x) MB/s | 2,345 MB/s | 34.0 -> **1.2 us** (29x) | 22.5 -> **2.2 ms** (**10x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,497** (47x) | **12,607** (4.2x) | **869** (1.23x) MB/s | 2,192 MB/s | 44.9 -> **0.7 us** (67x) | 27.6 -> **2.1 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,407** (26x) | **15,287** (5.7x) | **1,186** (1.7x) MB/s | 611 MB/s | 67.0 -> **1.1 us** (62x) | 41.0 -> **4.9 ms** (**8.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,186** (21x) | **44,297** (13x) | **1,470** (2.0x) MB/s | 610 MB/s | 53.9 -> **3.7 us** (15x) | 489.5 -> **32.2 ms** (**15x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 19.8ms -> 32.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,186 MB/s**, SSE2 `find_byte` **44,297 MB/s**, statcache **53.9 -> 3.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **489.5 ms** to **32.2 ms** (**15.2x faster**, saving **914.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 567 ms | 99 ms | 392 ms | `ccache`: 103 ms | **227 ms** (1.7x) | **1.8 ms** (223x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 51 ms | 143 ms | `sccache`: n/a | **63 ms** (2.3x) | **3.2 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3715 ms | 3747 ms | 3715 ms | Gradle `--build-cache`: 3593 ms | — | **2.0 ms** (1867x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 395 ms | 147 ms | 395 ms | `ccache`: 146 ms | **303 ms** (1.30x) | **3.9 ms** (100x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 110 ms | 246 ms | `sccache`: n/a | **82 ms** (3.0x) | **4.7 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5351 ms | 5258 ms | 5351 ms | Gradle `--build-cache`: 4907 ms | — | **3.8 ms** (1405x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 499 ms | 319 ms | 438 ms | `ccache`: 145 ms | **192 ms** (2.3x) | **1.0 ms** (442x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 177 ms | 65 ms | 174 ms | `sccache`: 167 ms | **55 ms** (3.2x) | **2.0 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4417 ms | 4251 ms | 4417 ms | Gradle `--build-cache`: 3818 ms | — | **1.3 ms** (3372x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 399 ms | 142 ms | 388 ms | `ccache`: 139 ms | **143 ms** (2.7x) | **1.1 ms** (359x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 237 ms | 106 ms | 232 ms | `sccache`: 214 ms | **56 ms** (4.1x) | **1.9 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5113 ms | 5004 ms | 5113 ms | Gradle `--build-cache`: 4674 ms | — | **1.1 ms** (4446x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 901 ms | 230 ms | 901 ms | `ccache`: 311 ms | **316 ms** (2.9x) | **2.1 ms** (427x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 574 ms | 212 ms | 480 ms | `sccache`: 592 ms | **246 ms** (2.0x) | **3.8 ms** (127x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6352 ms | 5248 ms | 6352 ms | Gradle `--build-cache`: 4558 ms | — | **2.7 ms** (2344x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1667 ms | 242 ms | 1637 ms | `ccache`: 337 ms | **1710 ms** (0.96x) | **5.6 ms** (292x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 431 ms | 196 ms | 565 ms | `sccache`: n/a | **162 ms** (3.5x) | **5.8 ms** (97x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6158 ms | 5981 ms | 6158 ms | Gradle `--build-cache`: 5765 ms | — | **9.9 ms** (620x) |

Total archived runs in [`history.json`](history.json): **49**.
