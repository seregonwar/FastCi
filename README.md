# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5f0f4ee`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,454** (26x) | **23,161** (19x) | **1,301** (1.8x) MB/s | 497 MB/s | 89.7 -> **0.9 us** (102x) | 66.6 -> **5.8 ms** (**12x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,377** (24x) | **7,915** (7.9x) | **736** (1.25x) MB/s | 298 MB/s | 169.1 -> **1.7 us** (97x) | 145.2 -> **10.5 ms** (**14x**) | 1x | 46.3 MiB |
| **Linux x64 (GCC)** | ASM | **8,815** (20x) | **46,439** (13x) | **1,528** (2.1x) MB/s | 2,197 MB/s | 34.2 -> **1.3 us** (26x) | 18.6 -> **2.3 ms** (**8.1x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,601** (47x) | **12,577** (4.3x) | **872** (1.23x) MB/s | 2,245 MB/s | 44.7 -> **0.7 us** (66x) | 39.6 -> **2.2 ms** (**18x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,286** (25x) | **17,857** (6.0x) | **1,172** (1.6x) MB/s | 1,848 MB/s | 54.3 -> **1.1 us** (50x) | 23.5 -> **5.3 ms** (**4.4x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,130** (21x) | **43,463** (13x) | **1,468** (2.1x) MB/s | 581 MB/s | 53.1 -> **4.2 us** (13x) | 345.4 -> **25.5 ms** (**14x**) | 2x | 5.4 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,130 MB/s**, SSE2 `find_byte` **43,463 MB/s**, statcache **53.1 -> 4.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **345.4 ms** to **25.5 ms** (**13.5x faster**, saving **639.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 583 ms | 106 ms | 352 ms | `ccache`: 113 ms | **235 ms** (1.5x) | **1.9 ms** (188x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 54 ms | 150 ms | `sccache`: n/a | **63 ms** (2.4x) | **3.4 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4106 ms | 3899 ms | 4106 ms | Gradle `--build-cache`: 3620 ms | — | **2.0 ms** (2063x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 374 ms | 142 ms | 370 ms | `ccache`: 137 ms | **292 ms** (1.27x) | **3.8 ms** (98x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 103 ms | 229 ms | `sccache`: n/a | **76 ms** (3.0x) | **4.6 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5220 ms | 5215 ms | 5220 ms | Gradle `--build-cache`: 4844 ms | — | **4.2 ms** (1231x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 459 ms | 149 ms | 505 ms | `ccache`: 148 ms | **163 ms** (3.1x) | **1.0 ms** (495x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 191 ms | 72 ms | 190 ms | `sccache`: 189 ms | **56 ms** (3.4x) | **2.2 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4521 ms | 4470 ms | 4521 ms | Gradle `--build-cache`: 4072 ms | — | **1.3 ms** (3399x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 404 ms | 152 ms | 398 ms | `ccache`: 147 ms | **154 ms** (2.6x) | **1.0 ms** (383x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 249 ms | 113 ms | 249 ms | `sccache`: 228 ms | **58 ms** (4.3x) | **2.0 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5762 ms | 5724 ms | 5762 ms | Gradle `--build-cache`: 5159 ms | — | **1.1 ms** (5010x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 402 ms | 137 ms | 404 ms | `ccache`: 199 ms | **213 ms** (1.9x) | **7.1 ms** (57x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 356 ms | 143 ms | 343 ms | `sccache`: 353 ms | **193 ms** (1.8x) | **2.5 ms** (137x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3018 ms | 3206 ms | 3018 ms | Gradle `--build-cache`: 2976 ms | — | **2.6 ms** (1174x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1841 ms | 259 ms | 1701 ms | `ccache`: 321 ms | **1724 ms** (0.99x) | **5.8 ms** (292x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 425 ms | 187 ms | 465 ms | `sccache`: n/a | **164 ms** (2.8x) | **5.9 ms** (79x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6361 ms | 6086 ms | 6361 ms | Gradle `--build-cache`: 5964 ms | — | **9.8 ms** (648x) |

Total archived runs in [`history.json`](history.json): **47**.
