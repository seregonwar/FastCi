# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`7fb33a2`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,564** (26x) | **23,156** (19x) | **1,317** (1.8x) MB/s | 493 MB/s | 95.1 -> **10.1 us** (9.4x) | 71.6 -> **6.4 ms** (**11x**) | 1x | 19.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,291** (24x) | **7,915** (8.0x) | **737** (1.23x) MB/s | 293 MB/s | 183.5 -> **14.7 us** (12x) | 146.5 -> **14.6 ms** (**10x**) | 1x | 52.8 MiB |
| **Linux x64 (GCC)** | ASM | **10,506** (21x) | **64,370** (16x) | **1,450** (3.2x) MB/s | 2,778 MB/s | 43.1 -> **8.3 us** (5.2x) | 66.6 -> **2.0 ms** (**34x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,534** (47x) | **12,572** (4.3x) | **878** (1.24x) MB/s | 2,296 MB/s | 50.4 -> **6.2 us** (8.1x) | 23.7 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,449** (25x) | **16,393** (5.9x) | **1,159** (1.6x) MB/s | 817 MB/s | 66.3 -> **14.3 us** (4.6x) | 27.4 -> **4.7 ms** (**5.8x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,081** (21x) | **32,967** (11x) | **1,213** (2.1x) MB/s | 474 MB/s | 130.4 -> **52.9 us** (2.5x) | 365.4 -> **42.0 ms** (**8.7x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.4ms -> 42.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,081 MB/s**, SSE2 `find_byte` **32,967 MB/s**, statcache **130.4 -> 52.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **365.4 ms** to **42.0 ms** (**8.7x faster**, saving **646.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 688 ms | 102 ms | 351 ms | `ccache`: 105 ms | **232 ms** (1.5x) | **2.2 ms** (159x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 52 ms | 145 ms | `sccache`: n/a | **63 ms** (2.3x) | **3.4 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3810 ms | 3976 ms | 3810 ms | Gradle `--build-cache`: 3559 ms | — | **2.1 ms** (1823x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 591 ms | 143 ms | 378 ms | `ccache`: 139 ms | **306 ms** (1.23x) | **4.1 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 237 ms | 109 ms | 241 ms | `sccache`: n/a | **83 ms** (2.9x) | **5.0 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5238 ms | 5024 ms | 5238 ms | Gradle `--build-cache`: 4616 ms | — | **4.8 ms** (1089x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 385 ms | 122 ms | 363 ms | `ccache`: 131 ms | **138 ms** (2.6x) | **1.1 ms** (321x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 168 ms | 63 ms | 162 ms | `sccache`: 145 ms | **51 ms** (3.2x) | **1.8 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3794 ms | 3657 ms | 3794 ms | Gradle `--build-cache`: 3262 ms | — | **1.3 ms** (2852x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 382 ms | 142 ms | 386 ms | `ccache`: 139 ms | **145 ms** (2.7x) | **1.1 ms** (364x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 101 ms | 231 ms | `sccache`: 205 ms | **55 ms** (4.2x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5054 ms | 4833 ms | 5054 ms | Gradle `--build-cache`: 4545 ms | — | **1.2 ms** (4319x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 856 ms | 208 ms | 691 ms | `ccache`: 320 ms | **290 ms** (2.4x) | **2.9 ms** (237x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 500 ms | 224 ms | 532 ms | `sccache`: 530 ms | **229 ms** (2.3x) | **3.7 ms** (145x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6363 ms | 5783 ms | 6363 ms | Gradle `--build-cache`: 5213 ms | — | **10.9 ms** (586x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2247 ms | 296 ms | 2260 ms | `ccache`: 429 ms | **2366 ms** (0.96x) | **10.8 ms** (210x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 496 ms | 229 ms | 504 ms | `sccache`: n/a | **195 ms** (2.6x) | **9.2 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8227 ms | 7954 ms | 8227 ms | Gradle `--build-cache`: 7410 ms | — | **28.5 ms** (288x) |

Total archived runs in [`history.json`](history.json): **57**.
