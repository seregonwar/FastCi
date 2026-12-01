# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0c481e3`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,428** (26x) | **23,153** (19x) | **1,287** (1.8x) MB/s | 488 MB/s | 89.5 -> **0.9 us** (95x) | 72.1 -> **6.4 ms** (**11x**) | 1x | 19.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,245** (24x) | **7,944** (7.8x) | **736** (1.26x) MB/s | 311 MB/s | 155.6 -> **1.6 us** (100x) | 157.6 -> **13.3 ms** (**12x**) | 1x | 58.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,625** (21x) | **64,228** (18x) | **1,430** (1.9x) MB/s | 2,941 MB/s | 29.0 -> **0.4 us** (69x) | 16.9 -> **1.5 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,354** (47x) | **12,630** (4.3x) | **880** (1.24x) MB/s | 2,274 MB/s | 44.8 -> **0.7 us** (66x) | 25.2 -> **2.0 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,749** (27x) | **5,597** (2.3x) | **714** (1.8x) MB/s | 1,047 MB/s | 49.7 -> **1.2 us** (42x) | 39.1 -> **7.1 ms** (**5.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,997** (21x) | **33,595** (14x) | **1,223** (2.1x) MB/s | 469 MB/s | 78.1 -> **4.4 us** (18x) | 507.1 -> **47.7 ms** (**11x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 27.8ms -> 47.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,997 MB/s**, SSE2 `find_byte` **33,595 MB/s**, statcache **78.1 -> 4.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **507.1 ms** to **47.7 ms** (**10.6x faster**, saving **918.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 561 ms | 107 ms | 359 ms | `ccache`: 109 ms | **237 ms** (1.5x) | **2.1 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 154 ms | 55 ms | 148 ms | `sccache`: n/a | **64 ms** (2.3x) | **3.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4313 ms | 4011 ms | 4313 ms | Gradle `--build-cache`: 3474 ms | — | **2.2 ms** (1926x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 800 ms | 144 ms | 381 ms | `ccache`: 139 ms | **295 ms** (1.29x) | **3.7 ms** (104x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 105 ms | 235 ms | `sccache`: n/a | **77 ms** (3.1x) | **4.4 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5074 ms | 4969 ms | 5074 ms | Gradle `--build-cache`: 4583 ms | — | **4.1 ms** (1226x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 91 ms | 339 ms | `ccache`: 94 ms | **98 ms** (3.5x) | **0.6 ms** (556x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 137 ms | 47 ms | 126 ms | `sccache`: 106 ms | **48 ms** (2.6x) | **1.6 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3895 ms | 3454 ms | 3895 ms | Gradle `--build-cache`: 3378 ms | — | **0.8 ms** (5193x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 389 ms | 145 ms | 382 ms | `ccache`: 146 ms | **149 ms** (2.6x) | **1.0 ms** (382x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 105 ms | 235 ms | `sccache`: 215 ms | **55 ms** (4.3x) | **1.8 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5304 ms | 5205 ms | 5304 ms | Gradle `--build-cache`: 4820 ms | — | **1.1 ms** (4652x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 909 ms | 229 ms | 937 ms | `ccache`: 445 ms | **331 ms** (2.8x) | **1.4 ms** (655x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 491 ms | 198 ms | 463 ms | `sccache`: 521 ms | **190 ms** (2.4x) | **3.5 ms** (131x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6990 ms | 7121 ms | 6990 ms | Gradle `--build-cache`: 5960 ms | — | **2.6 ms** (2699x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2347 ms | 320 ms | 2554 ms | `ccache`: 1380 ms | **2612 ms** (0.98x) | **7.9 ms** (325x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 517 ms | 252 ms | 541 ms | `sccache`: n/a | **209 ms** (2.6x) | **8.5 ms** (64x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8323 ms | 8064 ms | 8323 ms | Gradle `--build-cache`: 7625 ms | — | **14.6 ms** (568x) |

Total archived runs in [`history.json`](history.json): **46**.
