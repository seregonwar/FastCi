# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`453af91`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,849** (22x) | **16,237** (16x) | **1,026** (1.7x) MB/s | 332 MB/s | 170.1 -> **20.2 us** (8.4x) | 106.1 -> **9.9 ms** (**11x**) | 1x | 24.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,352** (24x) | **7,946** (7.9x) | **737** (1.18x) MB/s | 307 MB/s | 161.3 -> **14.6 us** (11x) | 172.1 -> **13.5 ms** (**13x**) | 1x | 53.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,488** (21x) | **64,123** (18x) | **1,461** (2.0x) MB/s | 2,726 MB/s | 33.2 -> **4.4 us** (7.6x) | 16.3 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,901** (48x) | **12,674** (4.1x) | **874** (1.24x) MB/s | 2,260 MB/s | 50.2 -> **6.2 us** (8.1x) | 24.7 -> **2.0 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,266** (28x) | **1,011** (0.63x) | **496** (0.97x) MB/s | 425 MB/s | 201.2 -> **48.8 us** (4.1x) | 72.5 -> **6.9 ms** (**10x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,081** (21x) | **35,864** (14x) | **1,140** (2.0x) MB/s | 477 MB/s | 106.7 -> **41.3 us** (2.6x) | 460.5 -> **37.9 ms** (**12x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.6ms -> 9.9ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 6.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,081 MB/s**, SSE2 `find_byte` **35,864 MB/s**, statcache **106.7 -> 41.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **460.5 ms** to **37.9 ms** (**12.1x faster**, saving **845.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 651 ms | 164 ms | 552 ms | `ccache`: 167 ms | **380 ms** (1.45x) | **3.5 ms** (158x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 200 ms | 77 ms | 207 ms | `sccache`: n/a | **114 ms** (1.8x) | **4.6 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5734 ms | 5645 ms | 5734 ms | Gradle `--build-cache`: 5288 ms | — | **3.6 ms** (1588x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 682 ms | 131 ms | 355 ms | `ccache`: 126 ms | **267 ms** (1.33x) | **3.8 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 215 ms | 99 ms | 215 ms | `sccache`: n/a | **123 ms** (1.7x) | **4.7 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4656 ms | 4432 ms | 4656 ms | Gradle `--build-cache`: 4199 ms | — | **4.5 ms** (1037x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 106 ms | 354 ms | `ccache`: 109 ms | **115 ms** (3.1x) | **0.8 ms** (460x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 146 ms | 52 ms | 144 ms | `sccache`: 121 ms | **67 ms** (2.1x) | **1.6 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3746 ms | 3596 ms | 3746 ms | Gradle `--build-cache`: 3634 ms | — | **0.8 ms** (4682x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 141 ms | 381 ms | `ccache`: 143 ms | **143 ms** (2.7x) | **1.1 ms** (343x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 104 ms | 237 ms | `sccache`: 209 ms | **95 ms** (2.5x) | **1.9 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5180 ms | 4980 ms | 5180 ms | Gradle `--build-cache`: 4571 ms | — | **1.2 ms** (4353x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 846 ms | 188 ms | 829 ms | `ccache`: 299 ms | **333 ms** (2.5x) | **2.0 ms** (421x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 494 ms | 230 ms | 490 ms | `sccache`: 509 ms | **327 ms** (1.5x) | **2.6 ms** (185x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6007 ms | 5592 ms | 6007 ms | Gradle `--build-cache`: 3805 ms | — | **3.7 ms** (1624x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2152 ms | 300 ms | 2096 ms | `ccache`: 419 ms | **2220 ms** (0.94x) | **9.1 ms** (230x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 502 ms | 235 ms | 506 ms | `sccache`: n/a | **310 ms** (1.6x) | **8.8 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7772 ms | 7485 ms | 7772 ms | Gradle `--build-cache`: 7181 ms | — | **14.0 ms** (556x) |

Total archived runs in [`history.json`](history.json): **75**.
