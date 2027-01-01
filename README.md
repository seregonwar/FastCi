# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8ff9406`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,891** (22x) | **16,154** (16x) | **1,044** (1.8x) MB/s | 337 MB/s | 102.6 -> **18.7 us** (5.5x) | 92.5 -> **10.1 ms** (**9.2x**) | 1x | 24.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,417** (24x) | **7,957** (8.2x) | **735** (1.27x) MB/s | 291 MB/s | 100.3 -> **16.9 us** (5.9x) | 137.5 -> **13.0 ms** (**11x**) | 1x | 58.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,434** (21x) | **61,743** (17x) | **1,463** (2.0x) MB/s | 2,614 MB/s | 34.2 -> **4.7 us** (7.2x) | 10.9 -> **1.4 ms** (**7.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,917** (48x) | **12,639** (4.3x) | **878** (1.24x) MB/s | 2,413 MB/s | 51.7 -> **8.2 us** (6.3x) | 16.8 -> **2.1 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,857** (24x) | **12,245** (5.0x) | **1,060** (1.9x) MB/s | 913 MB/s | 71.3 -> **15.6 us** (4.6x) | 48.0 -> **9.7 ms** (**5.0x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,999** (21x) | **39,306** (13x) | **1,054** (1.8x) MB/s | 474 MB/s | 105.5 -> **35.3 us** (3.0x) | 591.1 -> **42.5 ms** (**14x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,999 MB/s**, SSE2 `find_byte` **39,306 MB/s**, statcache **105.5 -> 35.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **591.1 ms** to **42.5 ms** (**13.9x faster**, saving **1097.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 950 ms | 160 ms | 549 ms | `ccache`: 164 ms · `sccache`: 182 ms | **184 ms** (3.0x) | **4.7 ms** (116x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 204 ms | 75 ms | 205 ms | `sccache`: 183 ms | **79 ms** (2.6x) | **5.7 ms** (36x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5841 ms | 5328 ms | 5841 ms | Gradle `--build-cache`: 5003 ms | — | **4.3 ms** (1346x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 409 ms | 137 ms | 366 ms | `ccache`: 136 ms · `sccache`: 151 ms | **156 ms** (2.3x) | **4.7 ms** (79x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 107 ms | 236 ms | `sccache`: 214 ms | **78 ms** (3.0x) | **5.6 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5122 ms | 5059 ms | 5122 ms | Gradle `--build-cache`: 4676 ms | — | **4.8 ms** (1074x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 365 ms | 108 ms | 356 ms | `ccache`: 107 ms · `sccache`: 118 ms | **87 ms** (4.1x) | **0.9 ms** (405x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 56 ms | 150 ms | `sccache`: 138 ms | **41 ms** (3.7x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4239 ms | 3934 ms | 4239 ms | Gradle `--build-cache`: 3832 ms | — | **0.9 ms** (4817x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 377 ms | 136 ms | 377 ms | `ccache`: 134 ms · `sccache`: 154 ms | **110 ms** (3.4x) | **1.3 ms** (287x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 104 ms | 238 ms | `sccache`: 208 ms | **52 ms** (4.6x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5004 ms | 4845 ms | 5004 ms | Gradle `--build-cache`: 4553 ms | — | **1.2 ms** (4068x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 874 ms | 217 ms | 892 ms | `ccache`: 397 ms · `sccache`: 372 ms | **210 ms** (4.2x) | **3.9 ms** (228x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 529 ms | 202 ms | 487 ms | `sccache`: 553 ms | **188 ms** (2.6x) | **4.0 ms** (121x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5515 ms | 5203 ms | 5515 ms | Gradle `--build-cache`: 4688 ms | — | **4.7 ms** (1183x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2042 ms | 251 ms | 2051 ms | `ccache`: 341 ms · `sccache`: 927 ms | **282 ms** (7.3x) | **5.2 ms** (393x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 459 ms | 207 ms | 458 ms | `sccache`: 598 ms | **183 ms** (2.5x) | **4.8 ms** (96x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7923 ms | 7642 ms | 7923 ms | Gradle `--build-cache`: 7146 ms | — | **7.7 ms** (1024x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **221**.
