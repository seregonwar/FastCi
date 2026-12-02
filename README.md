# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`3dc4199`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,501** (26x) | **22,661** (19x) | **1,300** (1.8x) MB/s | 499 MB/s | 95.7 -> **11.2 us** (8.5x) | 72.6 -> **6.0 ms** (**12x**) | 1x | 21.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,576** (25x) | **7,890** (8.0x) | **740** (1.20x) MB/s | 303 MB/s | 173.8 -> **12.4 us** (14x) | 166.1 -> **14.7 ms** (**11x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **8,852** (20x) | **46,451** (13x) | **1,538** (2.1x) MB/s | 2,340 MB/s | 42.9 -> **10.7 us** (4.0x) | 20.2 -> **2.3 ms** (**8.8x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,551** (47x) | **12,610** (4.1x) | **877** (1.24x) MB/s | 2,371 MB/s | 50.3 -> **6.1 us** (8.2x) | 25.7 -> **2.1 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,030** (28x) | **16,644** (6.0x) | **954** (1.7x) MB/s | 1,020 MB/s | 57.6 -> **15.1 us** (3.8x) | 65.4 -> **8.7 ms** (**7.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,926** (21x) | **35,746** (12x) | **1,225** (2.1x) MB/s | 494 MB/s | 132.2 -> **55.5 us** (2.4x) | 530.8 -> **39.2 ms** (**14x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,926 MB/s**, SSE2 `find_byte` **35,746 MB/s**, statcache **132.2 -> 55.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **530.8 ms** to **39.2 ms** (**13.5x faster**, saving **983.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 428 ms | 101 ms | 345 ms | `ccache`: 103 ms | **225 ms** (1.5x) | **2.1 ms** (163x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 50 ms | 139 ms | `sccache`: n/a | **85 ms** (1.6x) | **3.3 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3843 ms | 3652 ms | 3843 ms | Gradle `--build-cache`: 3528 ms | — | **2.0 ms** (1922x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 417 ms | 137 ms | 391 ms | `ccache`: 132 ms | **285 ms** (1.37x) | **3.9 ms** (99x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 215 ms | 98 ms | 217 ms | `sccache`: n/a | **124 ms** (1.8x) | **4.7 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4761 ms | 4670 ms | 4761 ms | Gradle `--build-cache`: 4472 ms | — | **3.9 ms** (1212x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 450 ms | 147 ms | 595 ms | `ccache`: 149 ms | **161 ms** (3.7x) | **1.2 ms** (492x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 179 ms | 68 ms | 184 ms | `sccache`: 176 ms | **85 ms** (2.2x) | **2.1 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4760 ms | 4466 ms | 4760 ms | Gradle `--build-cache`: 4378 ms | — | **1.5 ms** (3111x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 398 ms | 145 ms | 395 ms | `ccache`: 147 ms | **154 ms** (2.6x) | **1.2 ms** (329x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 252 ms | 109 ms | 238 ms | `sccache`: 217 ms | **107 ms** (2.2x) | **1.9 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5345 ms | 5235 ms | 5345 ms | Gradle `--build-cache`: 4935 ms | — | **1.3 ms** (3989x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 897 ms | 199 ms | 922 ms | `ccache`: 344 ms | **340 ms** (2.7x) | **2.1 ms** (441x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 541 ms | 204 ms | 478 ms | `sccache`: 533 ms | **406 ms** (1.18x) | **2.5 ms** (187x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5359 ms | 5375 ms | 5359 ms | Gradle `--build-cache`: 5334 ms | — | **2.8 ms** (1907x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2257 ms | 312 ms | 2298 ms | `ccache`: 462 ms | **2368 ms** (0.97x) | **11.4 ms** (201x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 513 ms | 246 ms | 563 ms | `sccache`: n/a | **369 ms** (1.5x) | **10.2 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 9297 ms | 9002 ms | 9297 ms | Gradle `--build-cache`: 8313 ms | — | **20.5 ms** (454x) |

Total archived runs in [`history.json`](history.json): **77**.
