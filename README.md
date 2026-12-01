# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`508d5a1`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,392** (26x) | **22,390** (18x) | **1,294** (1.8x) MB/s | 484 MB/s | 107.7 -> **0.9 us** (123x) | 80.1 -> **6.1 ms** (**13x**) | 1x | 20.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,224** (24x) | **8,032** (8.1x) | **735** (1.26x) MB/s | 289 MB/s | 155.4 -> **1.5 us** (105x) | 158.6 -> **13.3 ms** (**12x**) | 1x | 58.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,595** (21x) | **43,316** (15x) | **1,177** (2.0x) MB/s | 2,177 MB/s | 36.8 -> **0.5 us** (67x) | 26.9 -> **2.0 ms** (**14x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,541** (47x) | **12,530** (4.2x) | **873** (1.23x) MB/s | 2,257 MB/s | 44.7 -> **0.7 us** (67x) | 23.7 -> **1.9 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,233** (24x) | **16,238** (6.4x) | **1,215** (1.7x) MB/s | 978 MB/s | 54.9 -> **1.0 us** (54x) | 38.7 -> **6.4 ms** (**6.0x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,197** (21x) | **45,697** (13x) | **1,466** (2.0x) MB/s | 579 MB/s | 54.6 -> **3.6 us** (15x) | 387.2 -> **35.4 ms** (**11x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,197 MB/s**, SSE2 `find_byte` **45,697 MB/s**, statcache **54.6 -> 3.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **387.2 ms** to **35.4 ms** (**10.9x faster**, saving **703.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 490 ms | 112 ms | 360 ms | `ccache`: 114 ms | **225 ms** (1.6x) | **2.2 ms** (163x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 158 ms | 58 ms | 156 ms | `sccache`: n/a | **65 ms** (2.4x) | **3.4 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4275 ms | 4162 ms | 4275 ms | Gradle `--build-cache`: 4015 ms | — | **2.3 ms** (1827x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 405 ms | 148 ms | 394 ms | `ccache`: 299 ms | **282 ms** (1.40x) | **3.8 ms** (104x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 248 ms | 113 ms | 288 ms | `sccache`: n/a | **81 ms** (3.6x) | **4.7 ms** (61x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5378 ms | 5258 ms | 5378 ms | Gradle `--build-cache`: 4883 ms | — | **5.8 ms** (930x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 472 ms | 131 ms | 481 ms | `ccache`: 132 ms | **148 ms** (3.2x) | **0.9 ms** (540x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 188 ms | 65 ms | 186 ms | `sccache`: 153 ms | **65 ms** (2.9x) | **2.4 ms** (77x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5014 ms | 5028 ms | 5014 ms | Gradle `--build-cache`: 4569 ms | — | **1.0 ms** (4964x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 136 ms | 357 ms | `ccache`: 132 ms | **133 ms** (2.7x) | **0.9 ms** (380x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 225 ms | 98 ms | 221 ms | `sccache`: 199 ms | **54 ms** (4.1x) | **1.8 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4835 ms | 4702 ms | 4835 ms | Gradle `--build-cache`: 4381 ms | — | **1.1 ms** (4436x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 979 ms | 169 ms | 795 ms | `ccache`: 371 ms | **338 ms** (2.4x) | **1.5 ms** (544x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 477 ms | 187 ms | 487 ms | `sccache`: 575 ms | **191 ms** (2.6x) | **2.5 ms** (192x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7153 ms | 9240 ms | 7153 ms | Gradle `--build-cache`: 4830 ms | — | **3.4 ms** (2116x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1651 ms | 248 ms | 1636 ms | `ccache`: 381 ms | **1704 ms** (0.96x) | **5.5 ms** (300x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 425 ms | 198 ms | 422 ms | `sccache`: n/a | **160 ms** (2.6x) | **5.8 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6859 ms | 7055 ms | 6859 ms | Gradle `--build-cache`: 5530 ms | — | **9.4 ms** (727x) |

Total archived runs in [`history.json`](history.json): **42**.
