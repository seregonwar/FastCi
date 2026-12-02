# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ea01ab3`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,907** (22x) | **16,053** (16x) | **1,050** (1.8x) MB/s | 335 MB/s | 168.6 -> **21.4 us** (7.9x) | 109.5 -> **10.3 ms** (**11x**) | 1x | 21.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,287** (24x) | **8,041** (8.0x) | **737** (1.18x) MB/s | 294 MB/s | 166.2 -> **14.6 us** (11x) | 184.4 -> **14.8 ms** (**12x**) | 1x | 51.5 MiB |
| **Linux x64 (GCC)** | ASM | **6,950** (21x) | **36,021** (13x) | **1,194** (2.1x) MB/s | 1,741 MB/s | 56.0 -> **13.9 us** (4.0x) | 28.5 -> **2.9 ms** (**9.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,918** (48x) | **12,525** (4.1x) | **874** (1.25x) MB/s | 2,353 MB/s | 50.2 -> **6.1 us** (8.2x) | 34.1 -> **2.1 ms** (**16x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,309** (23x) | **16,064** (8.1x) | **892** (1.6x) MB/s | 793 MB/s | 58.4 -> **14.1 us** (4.1x) | 46.6 -> **9.5 ms** (**4.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,049** (21x) | **33,985** (13x) | **1,133** (2.0x) MB/s | 470 MB/s | 109.4 -> **42.3 us** (2.6x) | 661.3 -> **36.1 ms** (**18x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 6.5ms -> 9.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,049 MB/s**, SSE2 `find_byte` **33,985 MB/s**, statcache **109.4 -> 42.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **661.3 ms** to **36.1 ms** (**18.3x faster**, saving **1250.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 574 ms | 161 ms | 550 ms | `ccache`: 165 ms · `sccache`: 191 ms | **392 ms** (1.40x) | **3.4 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 206 ms | 78 ms | 205 ms | `sccache`: 189 ms | **123 ms** (1.7x) | **4.3 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5696 ms | 5704 ms | 5696 ms | Gradle `--build-cache`: 4969 ms | — | **3.8 ms** (1507x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 463 ms | 165 ms | 426 ms | `ccache`: 137 ms · `sccache`: 160 ms | **302 ms** (1.41x) | **4.2 ms** (102x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 111 ms | 246 ms | `sccache`: 227 ms | **125 ms** (2.0x) | **5.5 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5149 ms | 5070 ms | 5149 ms | Gradle `--build-cache`: 4583 ms | — | **4.5 ms** (1149x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 563 ms | 179 ms | 559 ms | `ccache`: 180 ms · `sccache`: 207 ms | **204 ms** (2.7x) | **1.5 ms** (370x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 221 ms | 82 ms | 218 ms | `sccache`: 202 ms | **93 ms** (2.3x) | **2.6 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5933 ms | 5716 ms | 5933 ms | Gradle `--build-cache`: 5248 ms | — | **1.8 ms** (3224x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 384 ms | 143 ms | 388 ms | `ccache`: 141 ms · `sccache`: 170 ms | **148 ms** (2.6x) | **1.1 ms** (356x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 235 ms | 106 ms | 240 ms | `sccache`: 213 ms | **96 ms** (2.5x) | **1.9 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5129 ms | 5122 ms | 5129 ms | Gradle `--build-cache`: 4698 ms | — | **1.3 ms** (4070x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 815 ms | 177 ms | 1001 ms | `ccache`: 369 ms · `sccache`: 325 ms | **546 ms** (1.8x) | **2.9 ms** (343x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 592 ms | 209 ms | 519 ms | `sccache`: 550 ms | **382 ms** (1.36x) | **5.0 ms** (105x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5401 ms | 5065 ms | 5401 ms | Gradle `--build-cache`: 4473 ms | — | **3.7 ms** (1444x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2157 ms | 389 ms | 2157 ms | `ccache`: 504 ms · `sccache`: 1463 ms | **476 ms** (4.5x) | **9.1 ms** (236x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 541 ms | 369 ms | 575 ms | `sccache`: 782 ms | **317 ms** (1.8x) | **7.8 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 10123 ms | 7717 ms | 10123 ms | Gradle `--build-cache`: 6996 ms | — | **14.3 ms** (707x) |

Total archived runs in [`history.json`](history.json): **100**.
