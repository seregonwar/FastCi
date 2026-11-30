# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`17a8c9d`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,072** (25x) | **23,033** (19x) | 689 MB/s | 475 MB/s | 171.0 -> **0.9 us** (192x) | 76.6 -> **6.0 ms** (**13x**) | 1x | 25.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,146** (24x) | **7,449** (7.4x) | 363 MB/s | 335 MB/s | 268.0 -> **1.3 us** (205x) | 157.2 -> **11.1 ms** (**14x**) | 1x | 54.6 MiB |
| **Linux x64 (GCC)** | ASM | **7,507** (21x) | **42,259** (15x) | 567 MB/s | 2,116 MB/s | 71.1 -> **0.5 us** (130x) | 31.5 -> **1.7 ms** (**18x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,864** (48x) | **12,555** (4.0x) | 367 MB/s | 2,394 MB/s | 101.6 -> **0.7 us** (151x) | 18.5 -> **1.7 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,229** (32x) | **15,894** (5.9x) | 258 MB/s | 618 MB/s | 227.2 -> **1.1 us** (214x) | 56.1 -> **10.7 ms** (**5.2x**) | 10x | 2.3 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,063** (21x) | **45,455** (26x) | 591 MB/s | 599 MB/s | 103.1 -> **3.8 us** (27x) | 540.8 -> **31.0 ms** (**17x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 6.1ms -> 10.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,063 MB/s**, SSE2 `find_byte` **45,455 MB/s**, statcache **103.1 -> 3.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **540.8 ms** to **31.0 ms** (**17.5x faster**, saving **1019.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 423 ms | 108 ms | 358 ms | `ccache`: 110 ms | **114 ms** (3.1x) | **2.0 ms** (180x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 51 ms | 140 ms | `sccache`: n/a | **62 ms** (2.3x) | **3.8 ms** (37x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4055 ms | 3952 ms | 4055 ms | Gradle `--build-cache`: 3724 ms | — | **2.2 ms** (1810x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 400 ms | 143 ms | 386 ms | `ccache`: 170 ms | **167 ms** (2.3x) | **3.3 ms** (116x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 239 ms | 109 ms | 244 ms | `sccache`: n/a | **81 ms** (3.0x) | **5.2 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5193 ms | 5178 ms | 5193 ms | Gradle `--build-cache`: 4704 ms | — | **3.8 ms** (1374x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 488 ms | 140 ms | 484 ms | `ccache`: 137 ms | **127 ms** (3.8x) | **0.8 ms** (576x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 192 ms | 69 ms | 196 ms | `sccache`: 165 ms | **57 ms** (3.5x) | **2.7 ms** (73x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5016 ms | 5182 ms | 5016 ms | Gradle `--build-cache`: 4428 ms | — | **0.9 ms** (5452x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 131 ms | 342 ms | `ccache`: 127 ms | **114 ms** (3.0x) | **0.9 ms** (376x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 207 ms | 97 ms | 206 ms | `sccache`: 181 ms | **53 ms** (3.9x) | **2.1 ms** (99x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4503 ms | 4601 ms | 4503 ms | Gradle `--build-cache`: 4100 ms | — | **1.0 ms** (4503x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1094 ms | 227 ms | 895 ms | `ccache`: 378 ms | **197 ms** (4.5x) | **1.3 ms** (678x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 494 ms | 194 ms | 455 ms | `sccache`: 583 ms | **145 ms** (3.1x) | **3.5 ms** (132x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3786 ms | 4433 ms | 3786 ms | Gradle `--build-cache`: 6978 ms | — | **8.7 ms** (433x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1672 ms | 477 ms | 1672 ms | `ccache`: 492 ms | **322 ms** (5.2x) | **6.7 ms** (251x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 414 ms | 198 ms | 418 ms | `sccache`: n/a | **289 ms** (1.45x) | **6.8 ms** (61x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6102 ms | 6009 ms | 6102 ms | Gradle `--build-cache`: 5529 ms | — | **10.3 ms** (590x) |

Total archived runs in [`history.json`](history.json): **7**.
