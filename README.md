# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b9768e4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,022** (21x) | **19,830** (17x) | **1,330** (1.8x) MB/s | 453 MB/s | 108.3 -> **1.9 us** (57x) | 112.6 -> **7.6 ms** (**15x**) | 1x | 27.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,223** (24x) | **7,712** (7.6x) | **739** (1.21x) MB/s | 307 MB/s | 151.6 -> **1.1 us** (133x) | 175.4 -> **10.2 ms** (**17x**) | 1x | 46.7 MiB |
| **Linux x64 (GCC)** | ASM | **7,955** (21x) | **38,854** (14x) | **1,271** (2.1x) MB/s | 1,790 MB/s | 38.5 -> **1.3 us** (29x) | 22.2 -> **2.8 ms** (**7.9x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,765** (47x) | **12,563** (4.3x) | **875** (1.23x) MB/s | 2,360 MB/s | 44.6 -> **0.7 us** (67x) | 22.1 -> **2.1 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,238** (23x) | **15,789** (5.8x) | **1,163** (1.7x) MB/s | 1,034 MB/s | 194.6 -> **1.1 us** (181x) | 22.8 -> **5.6 ms** (**4.1x**) | 10x | 2.9 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,503** (19x) | **37,795** (12x) | **1,214** (2.0x) MB/s | 476 MB/s | 63.2 -> **3.5 us** (18x) | 393.4 -> **31.9 ms** (**12x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,503 MB/s**, SSE2 `find_byte` **37,795 MB/s**, statcache **63.2 -> 3.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **393.4 ms** to **31.9 ms** (**12.3x faster**, saving **723.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 524 ms | 147 ms | 498 ms | `ccache`: 162 ms | **322 ms** (1.5x) | **2.6 ms** (191x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 179 ms | 66 ms | 190 ms | `sccache`: n/a | **72 ms** (2.7x) | **3.9 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4468 ms | 4419 ms | 4468 ms | Gradle `--build-cache`: 4093 ms | — | **3.1 ms** (1460x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 607 ms | 132 ms | 433 ms | `ccache`: 138 ms | **279 ms** (1.6x) | **3.6 ms** (120x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 104 ms | 228 ms | `sccache`: n/a | **77 ms** (3.0x) | **4.2 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4828 ms | 4738 ms | 4828 ms | Gradle `--build-cache`: 4334 ms | — | **4.0 ms** (1210x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 557 ms | 164 ms | 563 ms | `ccache`: 170 ms | **189 ms** (3.0x) | **1.1 ms** (490x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 202 ms | 76 ms | 200 ms | `sccache`: 185 ms | **58 ms** (3.4x) | **2.5 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5333 ms | 5555 ms | 5333 ms | Gradle `--build-cache`: 5022 ms | — | **1.6 ms** (3419x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 371 ms | 144 ms | 385 ms | `ccache`: 138 ms | **143 ms** (2.7x) | **0.9 ms** (423x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 104 ms | 227 ms | `sccache`: 201 ms | **54 ms** (4.2x) | **1.7 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4809 ms | 4639 ms | 4809 ms | Gradle `--build-cache`: 4367 ms | — | **1.1 ms** (4453x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 425 ms | 153 ms | 429 ms | `ccache`: 193 ms | **220 ms** (2.0x) | **1.2 ms** (367x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 350 ms | 145 ms | 361 ms | `sccache`: 337 ms | **186 ms** (1.9x) | **1.9 ms** (185x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3024 ms | 2824 ms | 3024 ms | Gradle `--build-cache`: 2877 ms | — | **1.9 ms** (1559x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1988 ms | 279 ms | 1959 ms | `ccache`: 366 ms | **2041 ms** (0.96x) | **5.8 ms** (339x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 510 ms | 227 ms | 486 ms | `sccache`: n/a | **190 ms** (2.6x) | **6.5 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7510 ms | 7274 ms | 7510 ms | Gradle `--build-cache`: 6918 ms | — | **9.5 ms** (790x) |

Total archived runs in [`history.json`](history.json): **53**.
