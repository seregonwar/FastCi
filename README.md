# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`57a83c8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,454** (26x) | **23,174** (19x) | **1,313** (1.9x) MB/s | 468 MB/s | 119.1 -> **10.5 us** (11x) | 76.6 -> **6.3 ms** (**12x**) | 1x | 21.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,230** (24x) | **7,969** (8.1x) | **736** (1.17x) MB/s | 294 MB/s | 183.2 -> **15.4 us** (12x) | 156.6 -> **11.7 ms** (**13x**) | 1x | 47.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,384** (20x) | **55,143** (15x) | **1,477** (2.0x) MB/s | 2,681 MB/s | 32.5 -> **4.1 us** (7.8x) | 17.2 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,836** (48x) | **12,793** (4.0x) | **873** (1.23x) MB/s | 2,432 MB/s | 50.2 -> **6.3 us** (7.9x) | 21.7 -> **2.0 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,708** (22x) | **13,873** (6.2x) | **1,088** (1.5x) MB/s | 1,583 MB/s | 65.0 -> **14.8 us** (4.4x) | 31.3 -> **5.9 ms** (**5.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,038** (21x) | **31,177** (14x) | **1,212** (2.0x) MB/s | 424 MB/s | 142.2 -> **55.5 us** (2.6x) | 487.5 -> **42.3 ms** (**12x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,038 MB/s**, SSE2 `find_byte` **31,177 MB/s**, statcache **142.2 -> 55.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **487.5 ms** to **42.3 ms** (**11.5x faster**, saving **890.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 533 ms | 114 ms | 358 ms | `ccache`: 112 ms · `sccache`: 123 ms | **243 ms** (1.47x) | **2.5 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 152 ms | 56 ms | 149 ms | `sccache`: 134 ms | **90 ms** (1.6x) | **3.5 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4245 ms | 4302 ms | 4245 ms | Gradle `--build-cache`: 3705 ms | — | **2.3 ms** (1878x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 393 ms | 150 ms | 392 ms | `ccache`: 144 ms · `sccache`: 162 ms | **317 ms** (1.24x) | **4.3 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 249 ms | 109 ms | 250 ms | `sccache`: 227 ms | **134 ms** (1.9x) | **5.2 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5476 ms | 5319 ms | 5476 ms | Gradle `--build-cache`: 5008 ms | — | **4.2 ms** (1292x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 106 ms | 351 ms | `ccache`: 138 ms · `sccache`: 117 ms | **112 ms** (3.1x) | **0.8 ms** (467x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 51 ms | 142 ms | `sccache`: 124 ms | **71 ms** (2.0x) | **1.7 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3989 ms | 3992 ms | 3989 ms | Gradle `--build-cache`: 3390 ms | — | **0.9 ms** (4585x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 386 ms | 143 ms | 390 ms | `ccache`: 146 ms · `sccache`: 164 ms | **145 ms** (2.7x) | **1.1 ms** (349x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 108 ms | 234 ms | `sccache`: 221 ms | **107 ms** (2.2x) | **1.9 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5254 ms | 5289 ms | 5254 ms | Gradle `--build-cache`: 4944 ms | — | **1.2 ms** (4306x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 760 ms | 152 ms | 666 ms | `ccache`: 312 ms · `sccache`: 266 ms | **290 ms** (2.3x) | **2.1 ms** (314x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 406 ms | 153 ms | 412 ms | `sccache`: 450 ms | **321 ms** (1.28x) | **2.7 ms** (152x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4430 ms | 4128 ms | 4430 ms | Gradle `--build-cache`: 4378 ms | — | **2.8 ms** (1565x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2331 ms | 316 ms | 2343 ms | `ccache`: 440 ms · `sccache`: 1645 ms | **503 ms** (4.7x) | **11.4 ms** (206x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 551 ms | 257 ms | 548 ms | `sccache`: 791 ms | **337 ms** (1.6x) | **10.2 ms** (54x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 9162 ms | 8517 ms | 9162 ms | Gradle `--build-cache`: 7760 ms | — | **17.2 ms** (533x) |

Total archived runs in [`history.json`](history.json): **101**.
