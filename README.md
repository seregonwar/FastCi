# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ce46f3c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,268** (25x) | **22,977** (19x) | 694 MB/s | 498 MB/s | 167.7 -> **0.8 us** (200x) | 68.3 -> **5.4 ms** (**13x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,459** (25x) | **7,927** (7.8x) | 364 MB/s | 333 MB/s | 262.1 -> **1.4 us** (182x) | 153.1 -> **11.1 ms** (**14x**) | 1x | 54.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,456** (21x) | **64,207** (17x) | 709 MB/s | 2,679 MB/s | 56.2 -> **0.4 us** (128x) | 16.5 -> **1.2 ms** (**14x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,922** (48x) | **12,669** (4.0x) | 364 MB/s | 2,379 MB/s | 102.2 -> **0.7 us** (149x) | 33.7 -> **2.1 ms** (**16x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,557** (22x) | **19,769** (6.5x) | 368 MB/s | 1,779 MB/s | 105.7 -> **0.9 us** (115x) | 21.0 -> **4.3 ms** (**4.9x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,223** (21x) | **44,759** (26x) | 587 MB/s | 608 MB/s | 103.1 -> **3.6 us** (28x) | 646.6 -> **27.7 ms** (**23x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,223 MB/s**, SSE2 `find_byte` **44,759 MB/s**, statcache **103.1 -> 3.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **646.6 ms** to **27.7 ms** (**23.3x faster**, saving **1237.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 413 ms | 102 ms | 349 ms | `ccache`: 103 ms | **111 ms** (3.1x) | **1.9 ms** (182x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 140 ms | 48 ms | 133 ms | `sccache`: n/a | **60 ms** (2.2x) | **3.9 ms** (34x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3740 ms | 4026 ms | 3740 ms | Gradle `--build-cache`: 3788 ms | — | **2.0 ms** (1833x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 140 ms | 389 ms | `ccache`: 139 ms | **161 ms** (2.4x) | **3.4 ms** (115x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 103 ms | 235 ms | `sccache`: n/a | **78 ms** (3.0x) | **5.1 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4967 ms | 4920 ms | 4967 ms | Gradle `--build-cache`: 4545 ms | — | **4.4 ms** (1139x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 109 ms | 354 ms | `ccache`: 108 ms | **101 ms** (3.5x) | **0.6 ms** (570x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 54 ms | 149 ms | `sccache`: 133 ms | **50 ms** (3.0x) | **1.8 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4126 ms | 3685 ms | 4126 ms | Gradle `--build-cache`: 3760 ms | — | **0.7 ms** (6159x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 424 ms | 471 ms | 386 ms | `ccache`: 144 ms | **134 ms** (2.9x) | **1.0 ms** (402x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 244 ms | 110 ms | 240 ms | `sccache`: 218 ms | **57 ms** (4.2x) | **2.2 ms** (110x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5277 ms | 5095 ms | 5277 ms | Gradle `--build-cache`: 4883 ms | — | **1.1 ms** (4932x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 386 ms | 133 ms | 382 ms | `ccache`: 197 ms | **145 ms** (2.6x) | **1.0 ms** (367x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 351 ms | 137 ms | 327 ms | `sccache`: 363 ms | **185 ms** (1.8x) | **2.3 ms** (142x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2759 ms | 2777 ms | 2759 ms | Gradle `--build-cache`: 2633 ms | — | **2.2 ms** (1254x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1646 ms | 260 ms | 1619 ms | `ccache`: 494 ms | **335 ms** (4.8x) | **6.3 ms** (258x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 416 ms | 192 ms | 418 ms | `sccache`: n/a | **169 ms** (2.5x) | **7.0 ms** (60x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6028 ms | 5808 ms | 6028 ms | Gradle `--build-cache`: 5482 ms | — | **10.2 ms** (589x) |

Total archived runs in [`history.json`](history.json): **4**.
