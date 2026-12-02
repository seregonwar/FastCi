# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`74039dd`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,898** (20x) | **20,353** (18x) | **1,329** (1.8x) MB/s | 442 MB/s | 124.4 -> **19.0 us** (6.6x) | 101.4 -> **8.2 ms** (**12x**) | 1x | 22.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,327** (24x) | **7,869** (7.8x) | **732** (1.26x) MB/s | 295 MB/s | 177.9 -> **19.3 us** (9.2x) | 165.6 -> **13.6 ms** (**12x**) | 1x | 54.5 MiB |
| **Linux x64 (GCC)** | ASM | **8,046** (21x) | **38,971** (14x) | **1,275** (2.2x) MB/s | 1,827 MB/s | 48.4 -> **10.6 us** (4.5x) | 23.6 -> **2.8 ms** (**8.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,926** (50x) | **12,669** (4.0x) | **878** (1.24x) MB/s | 2,488 MB/s | 49.4 -> **6.1 us** (8.1x) | 19.1 -> **1.8 ms** (**10x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,708** (26x) | **14,458** (7.3x) | **594** (1.12x) MB/s | 570 MB/s | 72.7 -> **35.6 us** (2.0x) | 98.6 -> **8.6 ms** (**11x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,620** (19x) | **40,872** (14x) | **1,090** (1.9x) MB/s | 478 MB/s | 97.9 -> **32.8 us** (3.0x) | 399.5 -> **37.3 ms** (**11x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 6.0ms -> 8.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,620 MB/s**, SSE2 `find_byte` **40,872 MB/s**, statcache **97.9 -> 32.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **399.5 ms** to **37.3 ms** (**10.7x faster**, saving **724.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 461 ms | 147 ms | 444 ms | `ccache`: 151 ms · `sccache`: 164 ms | **316 ms** (1.40x) | **2.9 ms** (154x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 178 ms | 67 ms | 178 ms | `sccache`: 174 ms | **104 ms** (1.7x) | **4.0 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4333 ms | 4410 ms | 4333 ms | Gradle `--build-cache`: 4166 ms | — | **3.0 ms** (1449x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 395 ms | 146 ms | 393 ms | `ccache`: 147 ms · `sccache`: 162 ms | **300 ms** (1.31x) | **4.2 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 110 ms | 244 ms | `sccache`: 221 ms | **140 ms** (1.7x) | **5.3 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5161 ms | 5132 ms | 5161 ms | Gradle `--build-cache`: 4564 ms | — | **4.0 ms** (1294x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 559 ms | 168 ms | 784 ms | `ccache`: 166 ms · `sccache`: 185 ms | **190 ms** (4.1x) | **1.4 ms** (568x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 198 ms | 73 ms | 195 ms | `sccache`: 180 ms | **90 ms** (2.2x) | **2.5 ms** (78x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5563 ms | 5654 ms | 5563 ms | Gradle `--build-cache`: 5088 ms | — | **1.7 ms** (3253x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 133 ms | 412 ms | `ccache`: 127 ms · `sccache`: 142 ms | **132 ms** (3.1x) | **1.1 ms** (378x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 210 ms | 94 ms | 211 ms | `sccache`: 183 ms | **76 ms** (2.8x) | **1.7 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4549 ms | 4539 ms | 4549 ms | Gradle `--build-cache`: 4092 ms | — | **1.1 ms** (3955x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 922 ms | 216 ms | 883 ms | `ccache`: 357 ms · `sccache`: 307 ms | **422 ms** (2.1x) | **2.7 ms** (329x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 609 ms | 207 ms | 558 ms | `sccache`: 651 ms | **474 ms** (1.18x) | **3.8 ms** (148x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6211 ms | 5455 ms | 6211 ms | Gradle `--build-cache`: 5807 ms | — | **4.7 ms** (1333x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2094 ms | 332 ms | 2050 ms | `ccache`: 428 ms · `sccache`: 1431 ms | **2180 ms** (0.94x) | **8.4 ms** (245x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 751 ms | 328 ms | 680 ms | `sccache`: 762 ms | **690 ms** (0.99x) | **7.1 ms** (95x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8258 ms | 7733 ms | 8258 ms | Gradle `--build-cache`: 7259 ms | — | **11.2 ms** (735x) |

Total archived runs in [`history.json`](history.json): **91**.
