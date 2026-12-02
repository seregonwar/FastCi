# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9d910f5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,426** (26x) | **22,875** (19x) | **1,297** (1.8x) MB/s | 484 MB/s | 102.0 -> **11.5 us** (8.9x) | 76.4 -> **6.8 ms** (**11x**) | 1x | 22.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,365** (24x) | **7,434** (7.5x) | **737** (1.25x) MB/s | 307 MB/s | 169.4 -> **14.4 us** (12x) | 134.8 -> **12.2 ms** (**11x**) | 1x | 53.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,650** (21x) | **64,205** (17x) | **1,471** (2.0x) MB/s | 2,639 MB/s | 32.6 -> **4.2 us** (7.7x) | 16.8 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,581** (50x) | **12,626** (4.0x) | **876** (1.24x) MB/s | 2,295 MB/s | 49.4 -> **6.2 us** (7.9x) | 23.6 -> **1.9 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,678** (24x) | **17,021** (5.9x) | **1,227** (1.6x) MB/s | 1,447 MB/s | 55.3 -> **13.2 us** (4.2x) | 27.9 -> **4.7 ms** (**6.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,015** (21x) | **39,696** (15x) | **1,224** (2.1x) MB/s | 491 MB/s | 129.6 -> **54.3 us** (2.4x) | 478.5 -> **36.3 ms** (**13x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,015 MB/s**, SSE2 `find_byte` **39,696 MB/s**, statcache **129.6 -> 54.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **478.5 ms** to **36.3 ms** (**13.2x faster**, saving **884.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 511 ms | 112 ms | 360 ms | `ccache`: 113 ms · `sccache`: 122 ms | **241 ms** (1.50x) | **2.3 ms** (159x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 153 ms | 54 ms | 151 ms | `sccache`: 136 ms | **92 ms** (1.6x) | **3.5 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4219 ms | 3679 ms | 4219 ms | Gradle `--build-cache`: 3659 ms | — | **2.6 ms** (1648x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 362 ms | 134 ms | 368 ms | `ccache`: 134 ms · `sccache`: 149 ms | **285 ms** (1.29x) | **3.9 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 224 ms | 100 ms | 223 ms | `sccache`: 194 ms | **106 ms** (2.1x) | **4.8 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4889 ms | 4778 ms | 4889 ms | Gradle `--build-cache`: 4436 ms | — | **4.3 ms** (1137x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 96 ms | 339 ms | `ccache`: 100 ms · `sccache`: 113 ms | **107 ms** (3.2x) | **0.8 ms** (440x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 143 ms | 49 ms | 135 ms | `sccache`: 120 ms | **68 ms** (2.0x) | **1.6 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4118 ms | 3953 ms | 4118 ms | Gradle `--build-cache`: 3545 ms | — | **0.8 ms** (5280x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 140 ms | 370 ms | `ccache`: 134 ms · `sccache`: 151 ms | **140 ms** (2.6x) | **1.1 ms** (339x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 102 ms | 228 ms | `sccache`: 200 ms | **113 ms** (2.0x) | **1.8 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4930 ms | 4872 ms | 4930 ms | Gradle `--build-cache`: 4754 ms | — | **1.2 ms** (4108x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 530 ms | 135 ms | 618 ms | `ccache`: 242 ms · `sccache`: 226 ms | **363 ms** (1.7x) | **1.9 ms** (325x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 462 ms | 252 ms | 436 ms | `sccache`: 508 ms | **265 ms** (1.6x) | **3.2 ms** (136x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3970 ms | 3116 ms | 3970 ms | Gradle `--build-cache`: 5105 ms | — | **3.0 ms** (1302x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2246 ms | 312 ms | 2267 ms | `ccache`: 445 ms · `sccache`: 1490 ms | **482 ms** (4.7x) | **10.4 ms** (218x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 512 ms | 245 ms | 500 ms | `sccache`: 718 ms | **309 ms** (1.6x) | **8.8 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7956 ms | 7750 ms | 7956 ms | Gradle `--build-cache`: 7319 ms | — | **16.0 ms** (497x) |

Total archived runs in [`history.json`](history.json): **97**.
