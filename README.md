# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e239662`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,036** (21x) | **18,356** (16x) | **1,347** (1.9x) MB/s | 445 MB/s | 123.6 -> **18.4 us** (6.7x) | 87.0 -> **8.3 ms** (**10x**) | 1x | 23.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,606** (25x) | **7,961** (7.9x) | **737** (1.20x) MB/s | 304 MB/s | 168.4 -> **15.7 us** (11x) | 145.0 -> **12.7 ms** (**11x**) | 1x | 59.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,604** (21x) | **63,972** (18x) | **1,481** (2.0x) MB/s | 2,733 MB/s | 32.9 -> **4.2 us** (7.9x) | 16.6 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,309** (47x) | **12,585** (4.0x) | **878** (1.24x) MB/s | 2,410 MB/s | 51.1 -> **6.3 us** (8.0x) | 29.3 -> **2.1 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,615** (34x) | **14,320** (7.8x) | **1,062** (1.5x) MB/s | 814 MB/s | 82.5 -> **30.2 us** (2.7x) | 60.9 -> **8.0 ms** (**7.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,169** (21x) | **45,403** (13x) | **1,467** (2.0x) MB/s | 615 MB/s | 83.5 -> **36.4 us** (2.3x) | 603.1 -> **26.4 ms** (**23x**) | 2x | 5.4 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,169 MB/s**, SSE2 `find_byte` **45,403 MB/s**, statcache **83.5 -> 36.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **603.1 ms** to **26.4 ms** (**22.8x faster**, saving **1153.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 442 ms | 155 ms | 437 ms | `ccache`: 145 ms | **314 ms** (1.39x) | **3.0 ms** (144x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 175 ms | 66 ms | 173 ms | `sccache`: n/a | **105 ms** (1.7x) | **4.0 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4202 ms | 4188 ms | 4202 ms | Gradle `--build-cache`: 4073 ms | — | **2.9 ms** (1454x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 525 ms | 135 ms | 349 ms | `ccache`: 128 ms | **275 ms** (1.27x) | **3.9 ms** (89x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 218 ms | 98 ms | 215 ms | `sccache`: n/a | **118 ms** (1.8x) | **4.7 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4701 ms | 4651 ms | 4701 ms | Gradle `--build-cache`: 4367 ms | — | **6.1 ms** (769x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 97 ms | 339 ms | `ccache`: 100 ms | **106 ms** (3.2x) | **0.8 ms** (452x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 140 ms | 48 ms | 132 ms | `sccache`: 109 ms | **66 ms** (2.0x) | **1.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3523 ms | 3882 ms | 3523 ms | Gradle `--build-cache`: 3136 ms | — | **0.8 ms** (4517x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 385 ms | 146 ms | 387 ms | `ccache`: 140 ms | **144 ms** (2.7x) | **1.1 ms** (355x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 226 ms | 103 ms | 227 ms | `sccache`: 197 ms | **104 ms** (2.2x) | **1.8 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4940 ms | 4708 ms | 4940 ms | Gradle `--build-cache`: 4440 ms | — | **1.2 ms** (4082x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 946 ms | 265 ms | 984 ms | `ccache`: 357 ms | **363 ms** (2.7x) | **2.9 ms** (342x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 641 ms | 293 ms | 686 ms | `sccache`: 825 ms | **391 ms** (1.8x) | **2.7 ms** (254x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7222 ms | 6292 ms | 7222 ms | Gradle `--build-cache`: 6661 ms | — | **3.7 ms** (1957x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1660 ms | 247 ms | 1686 ms | `ccache`: 330 ms | **1713 ms** (0.98x) | **7.3 ms** (232x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 452 ms | 204 ms | 435 ms | `sccache`: n/a | **357 ms** (1.22x) | **6.5 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6245 ms | 6050 ms | 6245 ms | Gradle `--build-cache`: 5700 ms | — | **11.4 ms** (549x) |

Total archived runs in [`history.json`](history.json): **81**.
