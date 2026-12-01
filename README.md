# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`625b568`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,557** (26x) | **23,004** (19x) | **1,304** (1.8x) MB/s | 512 MB/s | 83.8 -> **1.0 us** (88x) | 57.7 -> **6.3 ms** (**9.2x**) | 1x | 21.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,395** (24x) | **7,756** (7.8x) | **737** (1.20x) MB/s | 297 MB/s | 153.9 -> **1.5 us** (106x) | 162.7 -> **12.8 ms** (**13x**) | 1x | 58.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,539** (21x) | **64,190** (18x) | **1,480** (2.0x) MB/s | 2,796 MB/s | 28.7 -> **0.4 us** (69x) | 16.7 -> **1.3 ms** (**13x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,364** (49x) | **12,709** (4.4x) | **878** (1.24x) MB/s | 2,234 MB/s | 44.6 -> **0.8 us** (55x) | 34.5 -> **1.9 ms** (**18x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,255** (30x) | **15,094** (5.9x) | **1,068** (1.49x) MB/s | 888 MB/s | 50.5 -> **1.3 us** (38x) | 91.2 -> **7.0 ms** (**13x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,832** (18x) | **60,090** (16x) | **1,420** (2.0x) MB/s | 531 MB/s | 53.6 -> **2.8 us** (19x) | 384.4 -> **30.5 ms** (**13x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.9ms -> 7.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,832 MB/s**, SSE2 `find_byte` **60,090 MB/s**, statcache **53.6 -> 2.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **384.4 ms** to **30.5 ms** (**12.6x faster**, saving **707.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 693 ms | 90 ms | 328 ms | `ccache`: 89 ms | **194 ms** (1.7x) | **2.0 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 137 ms | 45 ms | 124 ms | `sccache`: n/a | **58 ms** (2.1x) | **3.1 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3908 ms | 3563 ms | 3908 ms | Gradle `--build-cache`: 3143 ms | — | **2.1 ms** (1818x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 431 ms | 145 ms | 380 ms | `ccache`: 143 ms | **267 ms** (1.42x) | **4.6 ms** (83x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 239 ms | 109 ms | 241 ms | `sccache`: n/a | **80 ms** (3.0x) | **4.9 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5129 ms | 5032 ms | 5129 ms | Gradle `--build-cache`: 4737 ms | — | **4.1 ms** (1260x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 344 ms | 97 ms | 347 ms | `ccache`: 104 ms | **115 ms** (3.0x) | **0.6 ms** (570x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 53 ms | 141 ms | `sccache`: 127 ms | **49 ms** (2.9x) | **1.6 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4107 ms | 4224 ms | 4107 ms | Gradle `--build-cache`: 3519 ms | — | **0.7 ms** (5550x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 138 ms | 412 ms | `ccache`: 144 ms | **138 ms** (3.0x) | **0.9 ms** (434x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 222 ms | 101 ms | 219 ms | `sccache`: 192 ms | **54 ms** (4.1x) | **1.8 ms** (120x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4729 ms | 4662 ms | 4729 ms | Gradle `--build-cache`: 4303 ms | — | **1.1 ms** (4299x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 952 ms | 192 ms | 830 ms | `ccache`: 281 ms | **363 ms** (2.3x) | **1.8 ms** (474x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 544 ms | 255 ms | 613 ms | `sccache`: 575 ms | **238 ms** (2.6x) | **2.7 ms** (226x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6104 ms | 5792 ms | 6104 ms | Gradle `--build-cache`: 5068 ms | — | **5.6 ms** (1088x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1589 ms | 319 ms | 1586 ms | `ccache`: 354 ms | **1649 ms** (0.96x) | **5.5 ms** (289x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 458 ms | 204 ms | 432 ms | `sccache`: n/a | **184 ms** (2.3x) | **4.9 ms** (89x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6722 ms | 6495 ms | 6722 ms | Gradle `--build-cache`: 6224 ms | — | **7.9 ms** (853x) |

Total archived runs in [`history.json`](history.json): **44**.
