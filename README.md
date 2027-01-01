# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9b831da`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,022** (21x) | **20,383** (18x) | **1,310** (1.8x) MB/s | 466 MB/s | 87.4 -> **16.3 us** (5.4x) | 85.3 -> **7.3 ms** (**12x**) | 1x | 23.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,406** (24x) | **8,090** (8.1x) | **733** (1.23x) MB/s | 296 MB/s | 99.9 -> **16.7 us** (6.0x) | 134.8 -> **12.1 ms** (**11x**) | 1x | 64.5 MiB |
| **Linux x64 (GCC)** | ASM | **10,317** (21x) | **61,450** (15x) | **1,393** (3.1x) MB/s | 2,615 MB/s | 44.3 -> **7.9 us** (5.6x) | 15.8 -> **2.2 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **23,018** (53x) | **16,672** (5.6x) | **1,011** (1.25x) MB/s | 3,020 MB/s | 43.0 -> **6.4 us** (6.7x) | 9.8 -> **1.2 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,904** (20x) | **15,979** (5.7x) | **1,195** (1.7x) MB/s | 831 MB/s | 144.5 -> **32.0 us** (4.5x) | 33.2 -> **4.7 ms** (**7.1x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,940** (21x) | **37,831** (13x) | **1,223** (2.1x) MB/s | 481 MB/s | 105.6 -> **34.8 us** (3.0x) | 471.1 -> **46.9 ms** (**10x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,940 MB/s**, SSE2 `find_byte` **37,831 MB/s**, statcache **105.6 -> 34.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **471.1 ms** to **46.9 ms** (**10.1x faster**, saving **848.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 507 ms | 146 ms | 471 ms | `ccache`: 144 ms · `sccache`: 164 ms | **160 ms** (3.0x) | **10.0 ms** (47x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 176 ms | 67 ms | 176 ms | `sccache`: 166 ms | **68 ms** (2.6x) | **9.7 ms** (18x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4465 ms | 4596 ms | 4465 ms | Gradle `--build-cache`: 3854 ms | — | **4.2 ms** (1076x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 376 ms | 134 ms | 366 ms | `ccache`: 250 ms · `sccache`: 152 ms | **151 ms** (2.4x) | **10.2 ms** (36x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 105 ms | 232 ms | `sccache`: 212 ms | **76 ms** (3.1x) | **8.9 ms** (26x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4991 ms | 4818 ms | 4991 ms | Gradle `--build-cache`: 4515 ms | — | **4.6 ms** (1083x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 405 ms | 140 ms | 434 ms | `ccache`: 138 ms · `sccache`: 158 ms | **118 ms** (3.7x) | **4.9 ms** (88x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 182 ms | 68 ms | 183 ms | `sccache`: 187 ms | **54 ms** (3.4x) | **5.7 ms** (32x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4340 ms | 4069 ms | 4340 ms | Gradle `--build-cache`: 3660 ms | — | **1.5 ms** (2894x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 235 ms | 110 ms | 230 ms | `ccache`: 76 ms · `sccache`: 90 ms | **60 ms** (3.8x) | **2.8 ms** (81x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 148 ms | 67 ms | 145 ms | `sccache`: 127 ms | **30 ms** (4.8x) | **2.9 ms** (50x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2567 ms | 2496 ms | 2567 ms | Gradle `--build-cache`: 2299 ms | — | **0.9 ms** (2951x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1016 ms | 141 ms | 790 ms | `ccache`: 259 ms · `sccache`: 227 ms | **147 ms** (5.4x) | **10.2 ms** (77x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 361 ms | 135 ms | 378 ms | `sccache`: 348 ms | **138 ms** (2.7x) | **9.8 ms** (39x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3238 ms | 3711 ms | 3238 ms | Gradle `--build-cache`: 3165 ms | — | **2.3 ms** (1426x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2117 ms | 254 ms | 2148 ms | `ccache`: 357 ms · `sccache`: 958 ms | **302 ms** (7.1x) | **32.1 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 483 ms | 218 ms | 471 ms | `sccache`: 610 ms | **185 ms** (2.5x) | **37.0 ms** (13x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7980 ms | 7721 ms | 7980 ms | Gradle `--build-cache`: 8448 ms | — | **8.1 ms** (986x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **232**.
