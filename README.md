# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`bd66b15`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,945** (22x) | **16,358** (16x) | **1,046** (1.8x) MB/s | 339 MB/s | 164.5 -> **20.9 us** (7.9x) | 119.4 -> **9.6 ms** (**12x**) | 1x | 25.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,296** (24x) | **7,844** (7.9x) | **738** (1.20x) MB/s | 293 MB/s | 186.8 -> **14.6 us** (13x) | 165.2 -> **13.1 ms** (**13x**) | 1x | 52.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,406** (21x) | **60,095** (16x) | **1,478** (2.0x) MB/s | 2,713 MB/s | 32.9 -> **4.4 us** (7.5x) | 16.5 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,312** (47x) | **12,485** (4.0x) | **877** (1.24x) MB/s | 2,473 MB/s | 50.2 -> **6.1 us** (8.2x) | 20.4 -> **1.9 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,421** (23x) | **16,925** (6.3x) | **1,245** (1.6x) MB/s | 2,088 MB/s | 55.6 -> **13.5 us** (4.1x) | 23.9 -> **4.2 ms** (**5.7x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,623** (21x) | **48,019** (12x) | **610** (1.34x) MB/s | 654 MB/s | 102.1 -> **24.4 us** (4.2x) | 386.6 -> **37.6 ms** (**10x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.0ms -> 9.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,623 MB/s**, SSE2 `find_byte` **48,019 MB/s**, statcache **102.1 -> 24.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **386.6 ms** to **37.6 ms** (**10.3x faster**, saving **698.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 559 ms | 160 ms | 556 ms | `ccache`: 160 ms | **381 ms** (1.46x) | **3.3 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 195 ms | 74 ms | 202 ms | `sccache`: n/a | **114 ms** (1.8x) | **4.5 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5396 ms | 5486 ms | 5396 ms | Gradle `--build-cache`: 5041 ms | — | **3.5 ms** (1546x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 499 ms | 143 ms | 372 ms | `ccache`: 139 ms | **460 ms** (0.81x) | **4.2 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 105 ms | 237 ms | `sccache`: n/a | **126 ms** (1.9x) | **4.7 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4869 ms | 4854 ms | 4869 ms | Gradle `--build-cache`: 4500 ms | — | **3.9 ms** (1249x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 353 ms | 105 ms | 355 ms | `ccache`: 109 ms | **112 ms** (3.2x) | **0.8 ms** (461x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 51 ms | 142 ms | `sccache`: 127 ms | **71 ms** (2.0x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4056 ms | 3537 ms | 4056 ms | Gradle `--build-cache`: 3624 ms | — | **0.8 ms** (5200x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 378 ms | 142 ms | 397 ms | `ccache`: 134 ms | **138 ms** (2.9x) | **1.1 ms** (345x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 107 ms | 239 ms | `sccache`: 212 ms | **107 ms** (2.2x) | **1.8 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5072 ms | 4931 ms | 5072 ms | Gradle `--build-cache`: 4560 ms | — | **1.3 ms** (4026x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 545 ms | 135 ms | 537 ms | `ccache`: 223 ms | **234 ms** (2.3x) | **1.7 ms** (314x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 329 ms | 131 ms | 330 ms | `sccache`: 371 ms | **263 ms** (1.25x) | **2.7 ms** (121x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3129 ms | 3053 ms | 3129 ms | Gradle `--build-cache`: 2784 ms | — | **2.5 ms** (1247x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1536 ms | 254 ms | 1506 ms | `ccache`: 318 ms | **1505 ms** (1.00x) | **6.3 ms** (239x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 403 ms | 174 ms | 396 ms | `sccache`: n/a | **265 ms** (1.50x) | **5.2 ms** (76x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5688 ms | 5519 ms | 5688 ms | Gradle `--build-cache`: 5288 ms | — | **11.1 ms** (512x) |

Total archived runs in [`history.json`](history.json): **78**.
