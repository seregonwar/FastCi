# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0809a72`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,422** (26x) | **23,266** (19x) | **1,314** (1.9x) MB/s | 471 MB/s | 101.3 -> **10.2 us** (9.9x) | 88.2 -> **6.7 ms** (**13x**) | 1x | 22.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,193** (24x) | **7,672** (7.8x) | **735** (1.23x) MB/s | 306 MB/s | 176.1 -> **15.6 us** (11x) | 156.9 -> **14.1 ms** (**11x**) | 1x | 57.2 MiB |
| **Linux x64 (GCC)** | ASM | **7,824** (20x) | **31,904** (11x) | **1,278** (2.2x) MB/s | 1,769 MB/s | 50.2 -> **10.6 us** (4.7x) | 32.6 -> **3.0 ms** (**11x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,363** (47x) | **12,587** (4.0x) | **877** (1.24x) MB/s | 2,245 MB/s | 50.5 -> **6.1 us** (8.3x) | 32.5 -> **2.0 ms** (**16x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,708** (27x) | **5,527** (2.5x) | **891** (1.7x) MB/s | 352 MB/s | 72.3 -> **13.8 us** (5.2x) | 83.9 -> **9.0 ms** (**9.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,175** (21x) | **61,697** (16x) | **1,367** (3.1x) MB/s | 728 MB/s | 76.7 -> **24.7 us** (3.1x) | 425.1 -> **27.1 ms** (**16x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.9ms -> 9.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,175 MB/s**, SSE2 `find_byte` **61,697 MB/s**, statcache **76.7 -> 24.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **425.1 ms** to **27.1 ms** (**15.7x faster**, saving **796.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 781 ms | 111 ms | 361 ms | `ccache`: 211 ms · `sccache`: 122 ms | **239 ms** (1.5x) | **2.6 ms** (141x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 159 ms | 55 ms | 146 ms | `sccache`: 131 ms | **90 ms** (1.6x) | **3.5 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3945 ms | 4210 ms | 3945 ms | Gradle `--build-cache`: 3651 ms | — | **2.1 ms** (1888x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 398 ms | 147 ms | 394 ms | `ccache`: 141 ms · `sccache`: 161 ms | **304 ms** (1.30x) | **4.2 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 244 ms | 109 ms | 244 ms | `sccache`: 217 ms | **134 ms** (1.8x) | **5.2 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5345 ms | 5257 ms | 5345 ms | Gradle `--build-cache`: 4693 ms | — | **4.2 ms** (1285x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 687 ms | 174 ms | 592 ms | `ccache`: 180 ms · `sccache`: 198 ms | **197 ms** (3.0x) | **1.4 ms** (414x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 217 ms | 80 ms | 218 ms | `sccache`: 203 ms | **96 ms** (2.3x) | **2.5 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5903 ms | 5658 ms | 5903 ms | Gradle `--build-cache`: 5621 ms | — | **1.8 ms** (3373x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 377 ms | 143 ms | 383 ms | `ccache`: 140 ms · `sccache`: 177 ms | **170 ms** (2.3x) | **1.3 ms** (304x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 235 ms | 105 ms | 231 ms | `sccache`: 214 ms | **116 ms** (2.0x) | **1.9 ms** (120x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5103 ms | 5114 ms | 5103 ms | Gradle `--build-cache`: 4765 ms | — | **1.4 ms** (3698x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 979 ms | 210 ms | 916 ms | `ccache`: 308 ms · `sccache`: 301 ms | **296 ms** (3.1x) | **2.0 ms** (456x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 492 ms | 171 ms | 482 ms | `sccache`: 492 ms | **381 ms** (1.26x) | **2.9 ms** (166x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5479 ms | 6378 ms | 5479 ms | Gradle `--build-cache`: 7436 ms | — | **6.8 ms** (812x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1365 ms | 211 ms | 1413 ms | `ccache`: 285 ms · `sccache`: 1024 ms | **304 ms** (4.6x) | **5.7 ms** (250x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 410 ms | 197 ms | 409 ms | `sccache`: 563 ms | **237 ms** (1.7x) | **4.9 ms** (84x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5085 ms | 5163 ms | 5085 ms | Gradle `--build-cache`: 4698 ms | — | **8.7 ms** (584x) |

Total archived runs in [`history.json`](history.json): **102**.
