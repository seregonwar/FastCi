# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e1a4bae`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,616** (26x) | **22,148** (18x) | **1,317** (1.8x) MB/s | 495 MB/s | 80.4 -> **0.9 us** (91x) | 61.4 -> **4.7 ms** (**13x**) | 1x | 21.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,255** (24x) | **7,916** (7.9x) | **736** (1.24x) MB/s | 294 MB/s | 159.0 -> **1.3 us** (118x) | 155.4 -> **11.5 ms** (**13x**) | 1x | 52.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,459** (21x) | **64,196** (17x) | **1,482** (2.0x) MB/s | 2,595 MB/s | 30.0 -> **0.4 us** (72x) | 16.5 -> **1.1 ms** (**15x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,506** (47x) | **12,612** (4.3x) | **876** (1.24x) MB/s | 2,491 MB/s | 44.5 -> **0.7 us** (67x) | 21.2 -> **1.9 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,742** (26x) | **13,683** (5.9x) | **965** (1.48x) MB/s | 1,013 MB/s | 59.9 -> **1.3 us** (47x) | 30.3 -> **4.4 ms** (**7.0x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,676** (19x) | **36,664** (13x) | **1,118** (1.9x) MB/s | 453 MB/s | 69.1 -> **3.6 us** (19x) | 389.9 -> **27.9 ms** (**14x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,676 MB/s**, SSE2 `find_byte` **36,664 MB/s**, statcache **69.1 -> 3.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **389.9 ms** to **27.9 ms** (**14.0x faster**, saving **724.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 475 ms | 92 ms | 333 ms | `ccache`: 88 ms | **98 ms** (3.4x) | **1.7 ms** (193x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 136 ms | 45 ms | 127 ms | `sccache`: n/a | **58 ms** (2.2x) | **2.9 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3732 ms | 3785 ms | 3732 ms | Gradle `--build-cache`: 3376 ms | — | **2.0 ms** (1875x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 400 ms | 145 ms | 386 ms | `ccache`: 142 ms | **171 ms** (2.3x) | **3.6 ms** (108x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 237 ms | 107 ms | 242 ms | `sccache`: n/a | **78 ms** (3.1x) | **4.2 ms** (57x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5174 ms | 5098 ms | 5174 ms | Gradle `--build-cache`: 4588 ms | — | **3.7 ms** (1402x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 359 ms | 111 ms | 366 ms | `ccache`: 108 ms | **100 ms** (3.6x) | **0.6 ms** (591x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 150 ms | 55 ms | 148 ms | `sccache`: 131 ms | **50 ms** (3.0x) | **1.6 ms** (94x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4308 ms | 3926 ms | 4308 ms | Gradle `--build-cache`: 3556 ms | — | **0.7 ms** (5902x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 139 ms | 372 ms | `ccache`: 138 ms | **131 ms** (2.8x) | **0.9 ms** (432x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 105 ms | 228 ms | `sccache`: 205 ms | **54 ms** (4.2x) | **1.7 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5020 ms | 4937 ms | 5020 ms | Gradle `--build-cache`: 4921 ms | — | **1.1 ms** (4781x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 883 ms | 190 ms | 663 ms | `ccache`: 426 ms | **259 ms** (2.6x) | **1.3 ms** (518x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 429 ms | 155 ms | 440 ms | `sccache`: 499 ms | **220 ms** (2.0x) | **3.0 ms** (147x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5719 ms | 7527 ms | 5719 ms | Gradle `--build-cache`: 4301 ms | — | **4.5 ms** (1285x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2036 ms | 296 ms | 2032 ms | `ccache`: 418 ms | **325 ms** (6.3x) | **5.4 ms** (374x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 517 ms | 331 ms | 508 ms | `sccache`: n/a | **197 ms** (2.6x) | **5.9 ms** (86x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7899 ms | 7644 ms | 7899 ms | Gradle `--build-cache`: 7263 ms | — | **9.3 ms** (848x) |

Total archived runs in [`history.json`](history.json): **17**.
