# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`dbbb22d`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,493** (26x) | **22,819** (19x) | **1,305** (1.8x) MB/s | 476 MB/s | 88.5 -> **10.3 us** (8.6x) | 79.6 -> **6.6 ms** (**12x**) | 1x | 29.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,272** (24x) | **7,273** (7.5x) | **735** (1.24x) MB/s | 295 MB/s | 169.8 -> **15.5 us** (11x) | 151.3 -> **13.8 ms** (**11x**) | 1x | 56.0 MiB |
| **Linux x64 (GCC)** | ASM | **7,869** (21x) | **35,320** (12x) | **1,169** (2.0x) MB/s | 1,816 MB/s | 48.4 -> **10.7 us** (4.5x) | 26.4 -> **3.1 ms** (**8.6x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,732** (47x) | **12,559** (4.0x) | **878** (1.24x) MB/s | 2,230 MB/s | 51.6 -> **6.3 us** (8.2x) | 24.3 -> **2.1 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,678** (25x) | **15,385** (5.4x) | **1,214** (1.7x) MB/s | 1,069 MB/s | 66.9 -> **17.5 us** (3.8x) | 25.0 -> **4.5 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,221** (21x) | **43,243** (12x) | **1,469** (2.0x) MB/s | 592 MB/s | 77.4 -> **28.0 us** (2.8x) | 398.6 -> **26.8 ms** (**15x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,221 MB/s**, SSE2 `find_byte` **43,243 MB/s**, statcache **77.4 -> 28.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **398.6 ms** to **26.8 ms** (**14.9x faster**, saving **743.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 467 ms | 111 ms | 363 ms | `ccache`: 108 ms | **239 ms** (1.5x) | **2.2 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 157 ms | 59 ms | 157 ms | `sccache`: n/a | **94 ms** (1.7x) | **3.4 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4231 ms | 4041 ms | 4231 ms | Gradle `--build-cache`: 3791 ms | — | **2.6 ms** (1633x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 377 ms | 137 ms | 1124 ms | `ccache`: 142 ms | **297 ms** (3.8x) | **4.2 ms** (268x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 103 ms | 229 ms | `sccache`: n/a | **111 ms** (2.1x) | **4.9 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4894 ms | 4844 ms | 4894 ms | Gradle `--build-cache`: 4573 ms | — | **5.5 ms** (882x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 575 ms | 168 ms | 572 ms | `ccache`: 170 ms | **194 ms** (2.9x) | **1.4 ms** (397x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 201 ms | 78 ms | 203 ms | `sccache`: 188 ms | **90 ms** (2.2x) | **2.5 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5669 ms | 5628 ms | 5669 ms | Gradle `--build-cache`: 4942 ms | — | **1.8 ms** (3221x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 142 ms | 371 ms | `ccache`: 137 ms | **143 ms** (2.6x) | **1.1 ms** (325x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 233 ms | 103 ms | 234 ms | `sccache`: 215 ms | **116 ms** (2.0x) | **1.9 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5284 ms | 5246 ms | 5284 ms | Gradle `--build-cache`: 4813 ms | — | **1.3 ms** (4128x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 544 ms | 139 ms | 548 ms | `ccache`: 237 ms | **324 ms** (1.7x) | **1.9 ms** (282x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 330 ms | 136 ms | 350 ms | `sccache`: 329 ms | **255 ms** (1.37x) | **2.3 ms** (150x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3064 ms | 3083 ms | 3064 ms | Gradle `--build-cache`: 3120 ms | — | **2.3 ms** (1332x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1652 ms | 431 ms | 1655 ms | `ccache`: 420 ms | **1700 ms** (0.97x) | **7.2 ms** (229x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 429 ms | 208 ms | 436 ms | `sccache`: n/a | **246 ms** (1.8x) | **6.2 ms** (71x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5975 ms | 5924 ms | 5975 ms | Gradle `--build-cache`: 5429 ms | — | **13.2 ms** (451x) |

Total archived runs in [`history.json`](history.json): **71**.
