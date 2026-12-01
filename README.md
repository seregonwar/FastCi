# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6b504f1`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,504** (26x) | **23,480** (19x) | **1,310** (1.8x) MB/s | 488 MB/s | 91.6 -> **0.9 us** (105x) | 89.2 -> **7.6 ms** (**12x**) | 1x | 22.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,621** (25x) | **7,993** (8.2x) | **741** (1.19x) MB/s | 315 MB/s | 152.5 -> **1.2 us** (126x) | 151.0 -> **11.8 ms** (**13x**) | 1x | 52.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,626** (21x) | **64,179** (17x) | **1,481** (2.0x) MB/s | 2,924 MB/s | 28.2 -> **0.4 us** (66x) | 17.0 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,899** (46x) | **12,384** (4.2x) | **878** (1.24x) MB/s | 2,297 MB/s | 45.2 -> **0.7 us** (66x) | 36.6 -> **2.0 ms** (**18x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,317** (24x) | **10,909** (4.2x) | **1,170** (1.6x) MB/s | 1,474 MB/s | 59.8 -> **1.0 us** (61x) | 31.6 -> **5.5 ms** (**5.7x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,044** (21x) | **43,924** (13x) | **1,467** (2.0x) MB/s | 603 MB/s | 56.1 -> **3.7 us** (15x) | 365.8 -> **29.7 ms** (**12x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 29.7x -> 23.7x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,044 MB/s**, SSE2 `find_byte` **43,924 MB/s**, statcache **56.1 -> 3.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **365.8 ms** to **29.7 ms** (**12.3x faster**, saving **672.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 549 ms | 108 ms | 410 ms | `ccache`: 114 ms | **213 ms** (1.9x) | **2.1 ms** (197x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 153 ms | 55 ms | 150 ms | `sccache`: n/a | **64 ms** (2.4x) | **3.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3863 ms | 3699 ms | 3863 ms | Gradle `--build-cache`: 3868 ms | — | **1.8 ms** (2100x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 368 ms | 137 ms | 357 ms | `ccache`: 124 ms | **241 ms** (1.49x) | **3.3 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 224 ms | 101 ms | 213 ms | `sccache`: n/a | **74 ms** (2.9x) | **4.1 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4779 ms | 4581 ms | 4779 ms | Gradle `--build-cache`: 4275 ms | — | **4.4 ms** (1079x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 336 ms | 94 ms | 340 ms | `ccache`: 95 ms | **93 ms** (3.6x) | **0.6 ms** (548x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 138 ms | 46 ms | 126 ms | `sccache`: 107 ms | **48 ms** (2.6x) | **1.6 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4031 ms | 3519 ms | 4031 ms | Gradle `--build-cache`: 3386 ms | — | **0.7 ms** (5599x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 406 ms | 148 ms | 396 ms | `ccache`: 144 ms | **146 ms** (2.7x) | **1.0 ms** (384x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 245 ms | 105 ms | 242 ms | `sccache`: 224 ms | **57 ms** (4.2x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5377 ms | 5342 ms | 5377 ms | Gradle `--build-cache`: 4905 ms | — | **1.1 ms** (4844x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 709 ms | 158 ms | 710 ms | `ccache`: 326 ms | **312 ms** (2.3x) | **2.3 ms** (303x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 412 ms | 156 ms | 394 ms | `sccache`: 480 ms | **214 ms** (1.8x) | **2.9 ms** (136x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5040 ms | 4405 ms | 5040 ms | Gradle `--build-cache`: 5781 ms | — | **5.7 ms** (880x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1762 ms | 229 ms | 1636 ms | `ccache`: 375 ms | **1688 ms** (0.97x) | **5.2 ms** (313x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 498 ms | 288 ms | 414 ms | `sccache`: n/a | **159 ms** (2.6x) | **5.7 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6315 ms | 6063 ms | 6315 ms | Gradle `--build-cache`: 6517 ms | — | **9.7 ms** (654x) |

Total archived runs in [`history.json`](history.json): **35**.
