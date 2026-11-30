# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8aef338`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,113** (21x) | **31,072** (16x) | **1,279** (2.9x) MB/s | 642 MB/s | 94.7 -> **2.0 us** (47x) | 106.1 -> **6.0 ms** (**18x**) | 1x | 22.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **8,005** (21x) | **7,358** (7.4x) | **558** (0.89x) MB/s | 147 MB/s | 381.8 -> **12.6 us** (30x) | 782.5 -> **36.1 ms** (**22x**) | 1x | 47.7 MiB |
| **Linux x64 (GCC)** | ASM | **10,046** (20x) | **63,060** (16x) | **1,422** (3.2x) MB/s | 2,623 MB/s | 36.7 -> **1.1 us** (33x) | 21.7 -> **1.9 ms** (**11x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,774** (48x) | **12,568** (4.3x) | **879** (1.24x) MB/s | 2,304 MB/s | 44.5 -> **0.7 us** (67x) | 24.7 -> **1.9 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,869** (24x) | **15,152** (6.4x) | **1,183** (1.7x) MB/s | 639 MB/s | 48.3 -> **1.2 us** (41x) | 35.6 -> **4.4 ms** (**8.0x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,506** (19x) | **31,546** (9.8x) | **1,198** (1.9x) MB/s | 462 MB/s | 73.0 -> **4.5 us** (16x) | 387.5 -> **39.2 ms** (**9.9x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 12.4ms -> 36.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,506 MB/s**, SSE2 `find_byte` **31,546 MB/s**, statcache **73.0 -> 4.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **387.5 ms** to **39.2 ms** (**9.9x faster**, saving **696.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 759 ms | 131 ms | 618 ms | `ccache`: 171 ms | **155 ms** (4.0x) | **2.2 ms** (276x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 179 ms | 68 ms | 184 ms | `sccache`: n/a | **70 ms** (2.6x) | **3.4 ms** (53x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3933 ms | 3848 ms | 3933 ms | Gradle `--build-cache`: 3746 ms | — | **2.4 ms** (1652x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 1790 ms | 928 ms | 819 ms | `ccache`: 449 ms | **584 ms** (1.40x) | **35.5 ms** (23x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 499 ms | 221 ms | 574 ms | `sccache`: n/a | **199 ms** (2.9x) | **46.6 ms** (12x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 6948 ms | 6672 ms | 6948 ms | Gradle `--build-cache`: 6273 ms | — | **6.5 ms** (1061x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 403 ms | 141 ms | 404 ms | `ccache`: 141 ms | **130 ms** (3.1x) | **0.9 ms** (459x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 176 ms | 68 ms | 215 ms | `sccache`: 179 ms | **55 ms** (3.9x) | **1.9 ms** (114x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3932 ms | 3768 ms | 3932 ms | Gradle `--build-cache`: 3630 ms | — | **1.2 ms** (3333x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 465 ms | 144 ms | 383 ms | `ccache`: 138 ms | **124 ms** (3.1x) | **0.9 ms** (416x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 188 ms | 223 ms | `sccache`: 202 ms | **54 ms** (4.1x) | **1.8 ms** (124x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4954 ms | 4880 ms | 4954 ms | Gradle `--build-cache`: 4665 ms | — | **1.1 ms** (4504x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 687 ms | 203 ms | 711 ms | `ccache`: 285 ms | **187 ms** (3.8x) | **1.4 ms** (490x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 469 ms | 157 ms | 390 ms | `sccache`: 437 ms | **253 ms** (1.5x) | **3.1 ms** (124x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5039 ms | 4576 ms | 5039 ms | Gradle `--build-cache`: 4514 ms | — | **2.2 ms** (2333x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2296 ms | 338 ms | 2235 ms | `ccache`: 412 ms | **365 ms** (6.1x) | **6.7 ms** (335x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 542 ms | 248 ms | 543 ms | `sccache`: n/a | **214 ms** (2.5x) | **7.1 ms** (77x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8122 ms | 7823 ms | 8122 ms | Gradle `--build-cache`: 7391 ms | — | **11.8 ms** (685x) |

Total archived runs in [`history.json`](history.json): **14**.
