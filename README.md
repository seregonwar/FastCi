# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6097de4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,972** (20x) | **30,591** (16x) | **1,278** (2.9x) MB/s | 618 MB/s | 96.6 -> **2.2 us** (44x) | 97.9 -> **7.0 ms** (**14x**) | 1x | 25.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,419** (24x) | **7,813** (7.8x) | **740** (1.20x) MB/s | 320 MB/s | 149.6 -> **1.3 us** (112x) | 140.4 -> **9.9 ms** (**14x**) | 1x | 45.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,436** (21x) | **63,064** (17x) | **1,463** (2.0x) MB/s | 2,603 MB/s | 29.0 -> **0.4 us** (70x) | 16.6 -> **1.4 ms** (**11x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,621** (47x) | **12,658** (4.4x) | **875** (1.24x) MB/s | 2,221 MB/s | 46.7 -> **0.7 us** (69x) | 97.2 -> **2.4 ms** (**40x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,500** (24x) | **16,713** (6.3x) | **1,226** (1.6x) MB/s | 1,792 MB/s | 44.8 -> **0.9 us** (48x) | 28.7 -> **4.9 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,638** (21x) | **49,464** (19x) | **1,408** (3.1x) MB/s | 671 MB/s | 77.2 -> **3.4 us** (23x) | 457.0 -> **19.8 ms** (**23x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.7x -> 20.3x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,638 MB/s**, SSE2 `find_byte` **49,464 MB/s**, statcache **77.2 -> 3.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **457.0 ms** to **19.8 ms** (**23.1x faster**, saving **874.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 399 ms | 138 ms | 406 ms | `ccache`: 142 ms | **302 ms** (1.34x) | **2.1 ms** (197x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 183 ms | 68 ms | 184 ms | `sccache`: n/a | **72 ms** (2.6x) | **3.5 ms** (52x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4110 ms | 4111 ms | 4110 ms | Gradle `--build-cache`: 3610 ms | — | **2.7 ms** (1517x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 354 ms | 127 ms | 346 ms | `ccache`: 126 ms | **275 ms** (1.26x) | **3.6 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 205 ms | 97 ms | 205 ms | `sccache`: n/a | **74 ms** (2.8x) | **4.2 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4426 ms | 4267 ms | 4426 ms | Gradle `--build-cache`: 3967 ms | — | **4.2 ms** (1064x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 349 ms | 102 ms | 351 ms | `ccache`: 108 ms | **113 ms** (3.1x) | **0.6 ms** (557x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 53 ms | 145 ms | `sccache`: 126 ms | **49 ms** (2.9x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4074 ms | 4061 ms | 4074 ms | Gradle `--build-cache`: 3430 ms | — | **0.8 ms** (5223x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 860 ms | 191 ms | 383 ms | `ccache`: 152 ms | **143 ms** (2.7x) | **1.0 ms** (387x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 105 ms | 238 ms | `sccache`: 206 ms | **54 ms** (4.4x) | **1.8 ms** (135x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5093 ms | 5051 ms | 5093 ms | Gradle `--build-cache`: 4655 ms | — | **1.1 ms** (4673x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 663 ms | 152 ms | 675 ms | `ccache`: 233 ms | **289 ms** (2.3x) | **1.4 ms** (500x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 466 ms | 167 ms | 448 ms | `sccache`: 577 ms | **209 ms** (2.1x) | **2.6 ms** (174x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4827 ms | 4034 ms | 4827 ms | Gradle `--build-cache`: 4259 ms | — | **2.5 ms** (1900x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1347 ms | 222 ms | 1373 ms | `ccache`: 345 ms | **1485 ms** (0.92x) | **4.6 ms** (300x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 395 ms | 191 ms | 399 ms | `sccache`: n/a | **157 ms** (2.5x) | **4.7 ms** (84x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5145 ms | 4930 ms | 5145 ms | Gradle `--build-cache`: 4733 ms | — | **7.3 ms** (704x) |

Total archived runs in [`history.json`](history.json): **48**.
