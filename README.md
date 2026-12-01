# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`be4571a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,491** (26x) | **22,126** (19x) | **1,311** (1.8x) MB/s | 475 MB/s | 93.7 -> **1.0 us** (98x) | 76.8 -> **6.3 ms** (**12x**) | 1x | 21.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,396** (24x) | **7,889** (8.1x) | **739** (1.19x) MB/s | 328 MB/s | 155.6 -> **1.3 us** (124x) | 158.6 -> **11.8 ms** (**13x**) | 1x | 48.0 MiB |
| **Linux x64 (GCC)** | ASM | **6,908** (20x) | **36,176** (13x) | **1,188** (2.1x) MB/s | 1,719 MB/s | 43.7 -> **1.5 us** (29x) | 21.4 -> **2.8 ms** (**7.7x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,865** (48x) | **12,655** (4.2x) | **875** (1.23x) MB/s | 2,354 MB/s | 44.9 -> **0.7 us** (67x) | 23.1 -> **2.1 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,449** (26x) | **16,438** (5.9x) | **1,007** (1.7x) MB/s | 875 MB/s | 120.8 -> **1.0 us** (118x) | 53.1 -> **5.8 ms** (**9.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,999** (21x) | **44,004** (13x) | **1,458** (2.0x) MB/s | 576 MB/s | 59.5 -> **3.7 us** (16x) | 404.0 -> **29.7 ms** (**14x**) | 2x | 5.4 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,999 MB/s**, SSE2 `find_byte` **44,004 MB/s**, statcache **59.5 -> 3.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **404.0 ms** to **29.7 ms** (**13.6x faster**, saving **748.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 555 ms | 105 ms | 353 ms | `ccache`: 105 ms | **120 ms** (2.9x) | **1.8 ms** (198x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 148 ms | 52 ms | 144 ms | `sccache`: n/a | **63 ms** (2.3x) | **3.4 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4196 ms | 3949 ms | 4196 ms | Gradle `--build-cache`: 3666 ms | — | **2.2 ms** (1942x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 371 ms | 138 ms | 370 ms | `ccache`: 136 ms | **167 ms** (2.2x) | **3.7 ms** (100x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 231 ms | 104 ms | 233 ms | `sccache`: n/a | **499 ms** (0.47x) | **4.4 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5028 ms | 4847 ms | 5028 ms | Gradle `--build-cache`: 4526 ms | — | **4.2 ms** (1206x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 580 ms | 188 ms | 582 ms | `ccache`: 187 ms | **172 ms** (3.4x) | **1.2 ms** (469x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 223 ms | 85 ms | 245 ms | `sccache`: 212 ms | **61 ms** (4.0x) | **2.7 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5515 ms | 5340 ms | 5515 ms | Gradle `--build-cache`: 4907 ms | — | **1.7 ms** (3322x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 401 ms | 149 ms | 401 ms | `ccache`: 144 ms | **130 ms** (3.1x) | **1.0 ms** (405x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 244 ms | 108 ms | 244 ms | `sccache`: 219 ms | **56 ms** (4.4x) | **1.8 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5276 ms | 5262 ms | 5276 ms | Gradle `--build-cache`: 4725 ms | — | **1.1 ms** (4669x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 954 ms | 184 ms | 924 ms | `ccache`: 347 ms | **241 ms** (3.8x) | **3.1 ms** (294x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 492 ms | 220 ms | 506 ms | `sccache`: 536 ms | **200 ms** (2.5x) | **4.5 ms** (113x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6765 ms | 4883 ms | 6765 ms | Gradle `--build-cache`: 5483 ms | — | **3.2 ms** (2141x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1852 ms | 285 ms | 1744 ms | `ccache`: 367 ms | **1780 ms** (0.98x) | **8.8 ms** (197x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 453 ms | 208 ms | 456 ms | `sccache`: n/a | **195 ms** (2.3x) | **6.1 ms** (75x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6607 ms | 6475 ms | 6607 ms | Gradle `--build-cache`: 6059 ms | — | **10.1 ms** (655x) |

Total archived runs in [`history.json`](history.json): **28**.
