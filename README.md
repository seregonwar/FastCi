# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6210c57`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,896** (22x) | **13,203** (13x) | **1,048** (1.8x) MB/s | 338 MB/s | 169.0 -> **20.9 us** (8.1x) | 113.2 -> **11.0 ms** (**10x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,129** (24x) | **7,876** (7.9x) | **736** (1.23x) MB/s | 311 MB/s | 178.6 -> **14.0 us** (13x) | 158.2 -> **13.3 ms** (**12x**) | 1x | 55.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,466** (21x) | **64,026** (17x) | **1,479** (2.0x) MB/s | 2,664 MB/s | 32.7 -> **4.3 us** (7.6x) | 16.9 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,448** (49x) | **12,651** (4.1x) | **879** (1.24x) MB/s | 2,585 MB/s | 49.3 -> **6.0 us** (8.3x) | 17.9 -> **1.8 ms** (**9.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,719** (32x) | **4,967** (5.8x) | **1,172** (1.6x) MB/s | 683 MB/s | 61.4 -> **15.5 us** (4.0x) | 53.3 -> **7.3 ms** (**7.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,208** (21x) | **44,362** (13x) | **1,459** (2.0x) MB/s | 592 MB/s | 81.7 -> **28.5 us** (2.9x) | 359.8 -> **25.6 ms** (**14x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,208 MB/s**, SSE2 `find_byte` **44,362 MB/s**, statcache **81.7 -> 28.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **359.8 ms** to **25.6 ms** (**14.1x faster**, saving **668.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 613 ms | 162 ms | 550 ms | `ccache`: 162 ms | **379 ms** (1.45x) | **3.4 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 197 ms | 76 ms | 201 ms | `sccache`: n/a | **116 ms** (1.7x) | **4.3 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5743 ms | 5514 ms | 5743 ms | Gradle `--build-cache`: 4873 ms | — | **3.6 ms** (1591x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 408 ms | 151 ms | 393 ms | `ccache`: 145 ms | **435 ms** (0.91x) | **4.2 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 107 ms | 240 ms | `sccache`: n/a | **119 ms** (2.0x) | **5.3 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5284 ms | 5188 ms | 5284 ms | Gradle `--build-cache`: 4964 ms | — | **4.1 ms** (1302x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 116 ms | 369 ms | `ccache`: 114 ms | **122 ms** (3.0x) | **0.8 ms** (486x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 161 ms | 58 ms | 159 ms | `sccache`: 150 ms | **77 ms** (2.1x) | **1.7 ms** (94x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4102 ms | 4184 ms | 4102 ms | Gradle `--build-cache`: 4021 ms | — | **0.8 ms** (4826x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 334 ms | 125 ms | 336 ms | `ccache`: 120 ms | **121 ms** (2.8x) | **1.0 ms** (323x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 204 ms | 92 ms | 200 ms | `sccache`: 175 ms | **96 ms** (2.1x) | **1.6 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4496 ms | 4337 ms | 4496 ms | Gradle `--build-cache`: 3943 ms | — | **1.1 ms** (4087x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1044 ms | 179 ms | 704 ms | `ccache`: 288 ms | **268 ms** (2.6x) | **1.9 ms** (379x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 607 ms | 198 ms | 535 ms | `sccache`: 393 ms | **274 ms** (1.9x) | **2.8 ms** (190x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4893 ms | 5239 ms | 4893 ms | Gradle `--build-cache`: 4983 ms | — | **3.7 ms** (1326x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1617 ms | 223 ms | 1580 ms | `ccache`: 301 ms | **1662 ms** (0.95x) | **7.1 ms** (223x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 389 ms | 184 ms | 392 ms | `sccache`: n/a | **237 ms** (1.7x) | **6.2 ms** (63x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5926 ms | 5688 ms | 5926 ms | Gradle `--build-cache`: 5287 ms | — | **10.6 ms** (559x) |

Total archived runs in [`history.json`](history.json): **69**.
