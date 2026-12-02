# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c2e4103`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,492** (26x) | **22,736** (19x) | **1,293** (1.8x) MB/s | 506 MB/s | 89.7 -> **10.1 us** (8.9x) | 84.7 -> **6.2 ms** (**14x**) | 1x | 24.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,388** (24x) | **7,770** (7.8x) | **739** (1.18x) MB/s | 287 MB/s | 181.5 -> **15.0 us** (12x) | 161.5 -> **14.4 ms** (**11x**) | 1x | 54.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,496** (21x) | **64,224** (17x) | **1,482** (2.0x) MB/s | 2,654 MB/s | 32.8 -> **4.2 us** (7.7x) | 16.7 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,657** (47x) | **12,574** (4.3x) | **879** (1.24x) MB/s | 2,308 MB/s | 50.7 -> **6.1 us** (8.3x) | 53.0 -> **2.0 ms** (**26x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,704** (29x) | **10,453** (5.5x) | **824** (1.31x) MB/s | 758 MB/s | 79.8 -> **18.8 us** (4.2x) | 64.4 -> **7.7 ms** (**8.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,624** (21x) | **54,770** (14x) | **1,406** (3.1x) MB/s | 773 MB/s | 65.1 -> **20.8 us** (3.1x) | 398.0 -> **20.7 ms** (**19x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,624 MB/s**, SSE2 `find_byte` **54,770 MB/s**, statcache **65.1 -> 20.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **398.0 ms** to **20.7 ms** (**19.3x faster**, saving **754.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 480 ms | 108 ms | 357 ms | `ccache`: 108 ms | **232 ms** (1.5x) | **2.3 ms** (155x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 155 ms | 55 ms | 148 ms | `sccache`: n/a | **88 ms** (1.7x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4022 ms | 3906 ms | 4022 ms | Gradle `--build-cache`: 3848 ms | — | **2.5 ms** (1584x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 374 ms | 143 ms | 367 ms | `ccache`: 137 ms | **291 ms** (1.26x) | **4.1 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 103 ms | 251 ms | `sccache`: n/a | **124 ms** (2.0x) | **5.0 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4925 ms | 4867 ms | 4925 ms | Gradle `--build-cache`: 4296 ms | — | **4.2 ms** (1167x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 350 ms | 104 ms | 355 ms | `ccache`: 103 ms | **110 ms** (3.2x) | **0.7 ms** (487x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 154 ms | 58 ms | 153 ms | `sccache`: 127 ms | **68 ms** (2.2x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3959 ms | 4144 ms | 3959 ms | Gradle `--build-cache`: 3703 ms | — | **0.8 ms** (4770x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 884 ms | 140 ms | 374 ms | `ccache`: 135 ms | **141 ms** (2.6x) | **1.1 ms** (346x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 229 ms | 102 ms | 230 ms | `sccache`: 206 ms | **82 ms** (2.8x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4932 ms | 4843 ms | 4932 ms | Gradle `--build-cache`: 4514 ms | — | **1.2 ms** (4110x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 763 ms | 178 ms | 690 ms | `ccache`: 280 ms | **315 ms** (2.2x) | **2.1 ms** (335x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 563 ms | 235 ms | 525 ms | `sccache`: 545 ms | **434 ms** (1.21x) | **2.7 ms** (195x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6573 ms | 5216 ms | 6573 ms | Gradle `--build-cache`: 5503 ms | — | **3.0 ms** (2191x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1306 ms | 200 ms | 1292 ms | `ccache`: 275 ms | **1382 ms** (0.94x) | **5.6 ms** (230x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 371 ms | 167 ms | 358 ms | `sccache`: n/a | **205 ms** (1.7x) | **4.5 ms** (80x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4753 ms | 4575 ms | 4753 ms | Gradle `--build-cache`: 4317 ms | — | **8.3 ms** (572x) |

Total archived runs in [`history.json`](history.json): **61**.
