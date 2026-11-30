# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`4b6facd`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,974** (21x) | **20,132** (17x) | **1,320** (1.8x) MB/s | 454 MB/s | 108.8 -> **2.3 us** (48x) | 112.1 -> **7.5 ms** (**15x**) | 1x | 22.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,394** (24x) | **7,916** (7.9x) | **735** (1.20x) MB/s | 298 MB/s | 160.5 -> **1.5 us** (108x) | 147.2 -> **11.8 ms** (**12x**) | 1x | 49.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,877** (20x) | **46,457** (13x) | **1,535** (2.1x) MB/s | 2,319 MB/s | 33.4 -> **1.2 us** (29x) | 19.5 -> **2.2 ms** (**8.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,218** (46x) | **12,630** (4.2x) | **877** (1.24x) MB/s | 2,266 MB/s | 45.0 -> **0.7 us** (67x) | 70.8 -> **3.4 ms** (**21x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,326** (24x) | **16,575** (5.9x) | **1,214** (1.7x) MB/s | 1,575 MB/s | 43.0 -> **0.9 us** (46x) | 25.9 -> **4.4 ms** (**5.9x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,084** (21x) | **45,096** (13x) | **1,470** (2.0x) MB/s | 593 MB/s | 57.7 -> **5.1 us** (11x) | 456.9 -> **29.5 ms** (**16x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 29.9x -> 23.6x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,084 MB/s**, SSE2 `find_byte` **45,096 MB/s**, statcache **57.7 -> 5.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **456.9 ms** to **29.5 ms** (**15.5x faster**, saving **854.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 446 ms | 148 ms | 447 ms | `ccache`: 150 ms | **167 ms** (2.7x) | **2.6 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 179 ms | 67 ms | 177 ms | `sccache`: n/a | **74 ms** (2.4x) | **3.8 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4540 ms | 4272 ms | 4540 ms | Gradle `--build-cache`: 4176 ms | — | **3.0 ms** (1534x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 415 ms | 137 ms | 365 ms | `ccache`: 135 ms | **163 ms** (2.2x) | **3.3 ms** (111x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 229 ms | 102 ms | 226 ms | `sccache`: n/a | **74 ms** (3.1x) | **4.2 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4690 ms | 4734 ms | 4690 ms | Gradle `--build-cache`: 4479 ms | — | **3.7 ms** (1271x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 451 ms | 149 ms | 453 ms | `ccache`: 179 ms | **137 ms** (3.3x) | **1.0 ms** (453x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 179 ms | 67 ms | 179 ms | `sccache`: 186 ms | **56 ms** (3.2x) | **2.1 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4515 ms | 4491 ms | 4515 ms | Gradle `--build-cache`: 4297 ms | — | **1.4 ms** (3320x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 977 ms | 370 ms | 1315 ms | `ccache`: 537 ms | **469 ms** (2.8x) | **1.3 ms** (1043x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 551 ms | 215 ms | 592 ms | `sccache`: 579 ms | **179 ms** (3.3x) | **2.1 ms** (275x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 6316 ms | 6347 ms | 6316 ms | Gradle `--build-cache`: 5606 ms | — | **1.6 ms** (3998x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 582 ms | 142 ms | 554 ms | `ccache`: 330 ms | **227 ms** (2.4x) | **1.3 ms** (436x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 383 ms | 152 ms | 360 ms | `sccache`: 392 ms | **178 ms** (2.0x) | **2.6 ms** (140x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3739 ms | 3676 ms | 3739 ms | Gradle `--build-cache`: 3643 ms | — | **3.1 ms** (1206x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1685 ms | 258 ms | 1715 ms | `ccache`: 983 ms | **2688 ms** (0.64x) | **5.6 ms** (306x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 463 ms | 251 ms | 1033 ms | `sccache`: n/a | **189 ms** (5.5x) | **6.2 ms** (166x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6403 ms | 6315 ms | 6403 ms | Gradle `--build-cache`: 5802 ms | — | **10.2 ms** (625x) |

Total archived runs in [`history.json`](history.json): **22**.
