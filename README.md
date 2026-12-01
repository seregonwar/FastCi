# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2fb3407`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,004** (21x) | **14,545** (16x) | **1,022** (1.8x) MB/s | 353 MB/s | 144.4 -> **2.4 us** (60x) | 113.9 -> **10.5 ms** (**11x**) | 1x | 26.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,481** (25x) | **7,820** (7.9x) | **736** (1.24x) MB/s | 289 MB/s | 159.1 -> **1.7 us** (95x) | 157.9 -> **11.5 ms** (**14x**) | 1x | 53.0 MiB |
| **Linux x64 (GCC)** | ASM | **6,915** (20x) | **35,992** (13x) | **1,187** (2.1x) MB/s | 1,814 MB/s | 42.8 -> **1.5 us** (28x) | 21.2 -> **2.8 ms** (**7.5x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,994** (48x) | **12,522** (4.2x) | **877** (1.24x) MB/s | 2,442 MB/s | 43.8 -> **0.7 us** (61x) | 20.3 -> **1.7 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,901** (32x) | **14,168** (9.2x) | **582** (1.10x) MB/s | 645 MB/s | 119.9 -> **2.9 us** (42x) | 61.4 -> **7.9 ms** (**7.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,003** (21x) | **35,036** (13x) | **1,135** (2.0x) MB/s | 462 MB/s | 70.2 -> **4.4 us** (16x) | 563.7 -> **35.0 ms** (**16x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 7.6ms -> 10.5ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.5ms -> 7.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,003 MB/s**, SSE2 `find_byte` **35,036 MB/s**, statcache **70.2 -> 4.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **563.7 ms** to **35.0 ms** (**16.1x faster**, saving **1057.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 645 ms | 180 ms | 555 ms | `ccache`: 183 ms | **359 ms** (1.5x) | **3.3 ms** (169x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 218 ms | 83 ms | 217 ms | `sccache`: n/a | **82 ms** (2.6x) | **4.9 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5341 ms | 5507 ms | 5341 ms | Gradle `--build-cache`: 4954 ms | — | **3.8 ms** (1409x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 398 ms | 147 ms | 389 ms | `ccache`: 143 ms | **277 ms** (1.40x) | **3.6 ms** (107x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 108 ms | 244 ms | `sccache`: n/a | **79 ms** (3.1x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5132 ms | 5024 ms | 5132 ms | Gradle `--build-cache`: 4443 ms | — | **3.9 ms** (1323x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 562 ms | 183 ms | 570 ms | `ccache`: 190 ms | **201 ms** (2.8x) | **1.2 ms** (459x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 225 ms | 85 ms | 227 ms | `sccache`: 207 ms | **62 ms** (3.6x) | **2.5 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5565 ms | 5518 ms | 5565 ms | Gradle `--build-cache`: 5150 ms | — | **1.7 ms** (3353x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 342 ms | 131 ms | 347 ms | `ccache`: 128 ms | **133 ms** (2.6x) | **0.9 ms** (386x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 221 ms | 99 ms | 216 ms | `sccache`: 190 ms | **53 ms** (4.1x) | **1.7 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4578 ms | 4554 ms | 4578 ms | Gradle `--build-cache`: 4271 ms | — | **1.1 ms** (4239x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1216 ms | 285 ms | 1054 ms | `ccache`: 489 ms | **426 ms** (2.5x) | **1.6 ms** (676x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 601 ms | 221 ms | 498 ms | `sccache`: 551 ms | **177 ms** (2.8x) | **2.6 ms** (195x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5199 ms | 4232 ms | 5199 ms | Gradle `--build-cache`: 4468 ms | — | **2.2 ms** (2311x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2183 ms | 326 ms | 2168 ms | `ccache`: 444 ms | **2256 ms** (0.96x) | **7.2 ms** (301x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 581 ms | 258 ms | 560 ms | `sccache`: n/a | **225 ms** (2.5x) | **10.2 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7938 ms | 7833 ms | 7938 ms | Gradle `--build-cache`: 7311 ms | — | **13.0 ms** (610x) |

Total archived runs in [`history.json`](history.json): **36**.
