# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`91a995b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,846** (21x) | **16,064** (16x) | **1,047** (1.8x) MB/s | 316 MB/s | 167.2 -> **21.1 us** (7.9x) | 112.5 -> **10.4 ms** (**11x**) | 1x | 27.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,490** (25x) | **7,930** (7.7x) | **736** (1.19x) MB/s | 300 MB/s | 168.5 -> **15.2 us** (11x) | 150.4 -> **13.0 ms** (**12x**) | 1x | 52.6 MiB |
| **Linux x64 (GCC)** | ASM | **7,915** (21x) | **42,890** (14x) | **1,282** (2.1x) MB/s | 1,890 MB/s | 48.2 -> **10.5 us** (4.6x) | 21.1 -> **2.8 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,601** (49x) | **12,622** (4.0x) | **878** (1.24x) MB/s | 2,338 MB/s | 50.3 -> **6.1 us** (8.2x) | 22.8 -> **2.0 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,233** (24x) | **16,107** (5.9x) | **1,205** (1.6x) MB/s | 1,106 MB/s | 67.2 -> **14.4 us** (4.7x) | 48.8 -> **7.7 ms** (**6.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,639** (21x) | **55,892** (15x) | **1,269** (3.1x) MB/s | 650 MB/s | 85.8 -> **29.5 us** (2.9x) | 493.4 -> **34.0 ms** (**14x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.5x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.6ms -> 10.4ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 7.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,639 MB/s**, SSE2 `find_byte` **55,892 MB/s**, statcache **85.8 -> 29.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **493.4 ms** to **34.0 ms** (**14.5x faster**, saving **918.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 846 ms | 166 ms | 568 ms | `ccache`: 170 ms | **396 ms** (1.43x) | **3.7 ms** (154x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 201 ms | 77 ms | 204 ms | `sccache`: n/a | **120 ms** (1.7x) | **4.6 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5811 ms | 5776 ms | 5811 ms | Gradle `--build-cache`: 5138 ms | — | **3.6 ms** (1601x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 377 ms | 138 ms | 386 ms | `ccache`: 136 ms | **300 ms** (1.29x) | **4.3 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 105 ms | 236 ms | `sccache`: n/a | **126 ms** (1.9x) | **5.0 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5053 ms | 4925 ms | 5053 ms | Gradle `--build-cache`: 4439 ms | — | **4.1 ms** (1233x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 556 ms | 163 ms | 554 ms | `ccache`: 161 ms | **186 ms** (3.0x) | **1.4 ms** (388x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 194 ms | 75 ms | 198 ms | `sccache`: 179 ms | **87 ms** (2.3x) | **2.5 ms** (80x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5395 ms | 5504 ms | 5395 ms | Gradle `--build-cache`: 5068 ms | — | **1.7 ms** (3155x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 359 ms | 133 ms | 347 ms | `ccache`: 132 ms | **149 ms** (2.3x) | **1.1 ms** (316x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 212 ms | 99 ms | 216 ms | `sccache`: 198 ms | **99 ms** (2.2x) | **1.8 ms** (121x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4772 ms | 4528 ms | 4772 ms | Gradle `--build-cache`: 4215 ms | — | **1.2 ms** (4044x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1046 ms | 248 ms | 908 ms | `ccache`: 380 ms | **383 ms** (2.4x) | **5.9 ms** (155x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 587 ms | 237 ms | 580 ms | `sccache`: 684 ms | **459 ms** (1.26x) | **3.8 ms** (152x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8857 ms | 6622 ms | 8857 ms | Gradle `--build-cache`: 6620 ms | — | **3.5 ms** (2560x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1502 ms | 252 ms | 1511 ms | `ccache`: 417 ms | **1585 ms** (0.95x) | **6.5 ms** (232x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 438 ms | 199 ms | 455 ms | `sccache`: n/a | **288 ms** (1.6x) | **5.8 ms** (79x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5846 ms | 5677 ms | 5846 ms | Gradle `--build-cache`: 5248 ms | — | **8.9 ms** (660x) |

Total archived runs in [`history.json`](history.json): **72**.
