# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ebfab39`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,537** (26x) | **22,252** (18x) | **1,312** (1.8x) MB/s | 478 MB/s | 95.2 -> **10.3 us** (9.2x) | 72.4 -> **6.3 ms** (**11x**) | 1x | 22.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,288** (24x) | **8,038** (8.1x) | **735** (1.17x) MB/s | 351 MB/s | 165.6 -> **16.0 us** (10x) | 160.0 -> **13.6 ms** (**12x**) | 1x | 45.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,468** (21x) | **64,189** (17x) | **1,480** (2.0x) MB/s | 2,778 MB/s | 32.5 -> **4.3 us** (7.6x) | 16.6 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,690** (47x) | **12,637** (4.3x) | **877** (1.24x) MB/s | 2,422 MB/s | 50.5 -> **6.4 us** (7.9x) | 26.7 -> **2.1 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,357** (36x) | **16,173** (9.2x) | **1,111** (1.8x) MB/s | 988 MB/s | 65.9 -> **26.4 us** (2.5x) | 36.4 -> **5.9 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,355** (21x) | **40,134** (13x) | **1,349** (2.0x) MB/s | 522 MB/s | 94.0 -> **31.8 us** (3.0x) | 497.5 -> **37.7 ms** (**13x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 20.7ms -> 37.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,355 MB/s**, SSE2 `find_byte` **40,134 MB/s**, statcache **94.0 -> 31.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **497.5 ms** to **37.7 ms** (**13.2x faster**, saving **919.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 583 ms | 106 ms | 355 ms | `ccache`: 110 ms | **236 ms** (1.5x) | **2.2 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 151 ms | 56 ms | 150 ms | `sccache`: n/a | **89 ms** (1.7x) | **3.5 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3792 ms | 3902 ms | 3792 ms | Gradle `--build-cache`: 3399 ms | — | **2.1 ms** (1772x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 144 ms | 379 ms | `ccache`: 141 ms | **302 ms** (1.26x) | **4.3 ms** (88x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 105 ms | 239 ms | `sccache`: n/a | **141 ms** (1.7x) | **5.1 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5207 ms | 4937 ms | 5207 ms | Gradle `--build-cache`: 4635 ms | — | **4.8 ms** (1085x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 357 ms | 106 ms | 356 ms | `ccache`: 108 ms | **115 ms** (3.1x) | **0.8 ms** (445x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 150 ms | 54 ms | 149 ms | `sccache`: 131 ms | **71 ms** (2.1x) | **1.7 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3968 ms | 4166 ms | 3968 ms | Gradle `--build-cache`: 3458 ms | — | **0.9 ms** (4614x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 402 ms | 147 ms | 397 ms | `ccache`: 148 ms | **148 ms** (2.7x) | **1.1 ms** (357x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 246 ms | 111 ms | 246 ms | `sccache`: 221 ms | **107 ms** (2.3x) | **2.0 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5033 ms | 5013 ms | 5033 ms | Gradle `--build-cache`: 4595 ms | — | **1.2 ms** (4194x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 904 ms | 229 ms | 756 ms | `ccache`: 292 ms | **366 ms** (2.1x) | **2.0 ms** (369x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 465 ms | 193 ms | 420 ms | `sccache`: 509 ms | **271 ms** (1.6x) | **3.5 ms** (119x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4900 ms | 4213 ms | 4900 ms | Gradle `--build-cache`: 4912 ms | — | **4.4 ms** (1124x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1994 ms | 291 ms | 1967 ms | `ccache`: 387 ms | **2082 ms** (0.94x) | **8.1 ms** (244x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 564 ms | 229 ms | 479 ms | `sccache`: n/a | **309 ms** (1.6x) | **7.4 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7327 ms | 7076 ms | 7327 ms | Gradle `--build-cache`: 6757 ms | — | **12.9 ms** (567x) |

Total archived runs in [`history.json`](history.json): **62**.
