# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1959cf5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,501** (26x) | **23,546** (19x) | **1,302** (1.9x) MB/s | 529 MB/s | 110.2 -> **1.0 us** (114x) | 60.4 -> **5.6 ms** (**11x**) | 1x | 22.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,426** (24x) | **7,882** (8.2x) | **739** (1.19x) MB/s | 280 MB/s | 161.4 -> **1.6 us** (102x) | 147.9 -> **13.7 ms** (**11x**) | 1x | 51.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,445** (21x) | **61,375** (17x) | **1,477** (2.0x) MB/s | 2,652 MB/s | 28.7 -> **0.4 us** (69x) | 16.5 -> **1.4 ms** (**12x**) | 1x | 13.7 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,655** (47x) | **12,692** (4.3x) | **877** (1.24x) MB/s | 2,367 MB/s | 44.5 -> **0.7 us** (65x) | 20.6 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,246** (31x) | **9,266** (4.3x) | **549** (0.98x) MB/s | 501 MB/s | 54.7 -> **1.2 us** (47x) | 63.6 -> **7.4 ms** (**8.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,967** (21x) | **34,914** (13x) | **1,227** (2.1x) MB/s | 482 MB/s | 75.6 -> **4.8 us** (16x) | 442.7 -> **43.8 ms** (**10x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 21.3ms -> 43.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,967 MB/s**, SSE2 `find_byte` **34,914 MB/s**, statcache **75.6 -> 4.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **442.7 ms** to **43.8 ms** (**10.1x faster**, saving **797.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 604 ms | 104 ms | 348 ms | `ccache`: 105 ms | **116 ms** (3.0x) | **2.1 ms** (167x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 150 ms | 52 ms | 143 ms | `sccache`: n/a | **62 ms** (2.3x) | **3.3 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3741 ms | 4040 ms | 3741 ms | Gradle `--build-cache`: 3349 ms | — | **1.9 ms** (1979x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 382 ms | 142 ms | 373 ms | `ccache`: 134 ms | **164 ms** (2.3x) | **3.3 ms** (112x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 237 ms | 108 ms | 242 ms | `sccache`: n/a | **78 ms** (3.1x) | **4.7 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4980 ms | 4838 ms | 4980 ms | Gradle `--build-cache`: 4508 ms | — | **4.3 ms** (1148x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 351 ms | 103 ms | 354 ms | `ccache`: 104 ms | **97 ms** (3.7x) | **0.7 ms** (536x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 146 ms | 52 ms | 144 ms | `sccache`: 129 ms | **49 ms** (2.9x) | **1.6 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3573 ms | 3542 ms | 3573 ms | Gradle `--build-cache`: 3661 ms | — | **0.7 ms** (4829x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 390 ms | 144 ms | 381 ms | `ccache`: 144 ms | **132 ms** (2.9x) | **1.0 ms** (367x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 106 ms | 241 ms | `sccache`: 221 ms | **55 ms** (4.4x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5072 ms | 5078 ms | 5072 ms | Gradle `--build-cache`: 4621 ms | — | **1.2 ms** (4373x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 778 ms | 208 ms | 909 ms | `ccache`: 369 ms | **289 ms** (3.1x) | **1.7 ms** (526x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 551 ms | 212 ms | 555 ms | `sccache`: 724 ms | **202 ms** (2.7x) | **2.9 ms** (194x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6556 ms | 6579 ms | 6556 ms | Gradle `--build-cache`: 5644 ms | — | **2.7 ms** (2428x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2287 ms | 301 ms | 2286 ms | `ccache`: 423 ms | **345 ms** (6.6x) | **7.6 ms** (300x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 528 ms | 249 ms | 514 ms | `sccache`: n/a | **206 ms** (2.5x) | **9.9 ms** (52x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8360 ms | 8071 ms | 8360 ms | Gradle `--build-cache`: 7454 ms | — | **14.4 ms** (581x) |

Total archived runs in [`history.json`](history.json): **19**.
