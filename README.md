# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`168678a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,979** (21x) | **16,139** (16x) | **1,050** (1.8x) MB/s | 334 MB/s | 169.2 -> **20.8 us** (8.1x) | 111.4 -> **10.9 ms** (**10x**) | 1x | 22.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,390** (24x) | **7,964** (7.9x) | **735** (1.25x) MB/s | 308 MB/s | 182.2 -> **17.4 us** (10x) | 150.5 -> **12.2 ms** (**12x**) | 1x | 55.7 MiB |
| **Linux x64 (GCC)** | ASM | **7,934** (21x) | **38,396** (14x) | **1,264** (2.1x) MB/s | 1,776 MB/s | 49.0 -> **11.0 us** (4.5x) | 28.9 -> **2.9 ms** (**10x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,690** (45x) | **12,673** (4.0x) | **878** (1.24x) MB/s | 2,278 MB/s | 50.2 -> **6.3 us** (8.0x) | 34.2 -> **2.1 ms** (**16x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,901** (25x) | **16,690** (6.0x) | **1,194** (2.2x) MB/s | 1,092 MB/s | 58.4 -> **14.2 us** (4.1x) | 38.7 -> **7.2 ms** (**5.4x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,959** (21x) | **43,684** (13x) | **1,463** (2.0x) MB/s | 587 MB/s | 86.6 -> **33.7 us** (2.6x) | 409.4 -> **41.1 ms** (**10.0x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,959 MB/s**, SSE2 `find_byte` **43,684 MB/s**, statcache **86.6 -> 33.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **409.4 ms** to **41.1 ms** (**10.0x faster**, saving **736.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 585 ms | 418 ms | 572 ms | `ccache`: 168 ms | **389 ms** (1.47x) | **3.3 ms** (173x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 208 ms | 77 ms | 205 ms | `sccache`: n/a | **118 ms** (1.7x) | **4.5 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5641 ms | 5711 ms | 5641 ms | Gradle `--build-cache`: 5236 ms | — | **4.1 ms** (1376x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 376 ms | 140 ms | 366 ms | `ccache`: 139 ms | **290 ms** (1.26x) | **4.0 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 224 ms | 104 ms | 227 ms | `sccache`: n/a | **128 ms** (1.8x) | **5.0 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4871 ms | 4795 ms | 4871 ms | Gradle `--build-cache`: 4380 ms | — | **4.5 ms** (1090x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 557 ms | 167 ms | 570 ms | `ccache`: 173 ms | **189 ms** (3.0x) | **1.4 ms** (413x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 215 ms | 75 ms | 203 ms | `sccache`: 188 ms | **91 ms** (2.2x) | **2.5 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5773 ms | 5573 ms | 5773 ms | Gradle `--build-cache`: 5253 ms | — | **1.7 ms** (3396x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 410 ms | 149 ms | 406 ms | `ccache`: 153 ms | **153 ms** (2.7x) | **1.2 ms** (336x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 246 ms | 113 ms | 245 ms | `sccache`: 231 ms | **91 ms** (2.7x) | **1.9 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5507 ms | 5395 ms | 5507 ms | Gradle `--build-cache`: 5136 ms | — | **1.4 ms** (3851x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 868 ms | 235 ms | 873 ms | `ccache`: 355 ms | **436 ms** (2.0x) | **5.1 ms** (172x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 448 ms | 169 ms | 461 ms | `sccache`: 535 ms | **383 ms** (1.20x) | **4.8 ms** (96x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6144 ms | 9141 ms | 6144 ms | Gradle `--build-cache`: 5996 ms | — | **7.3 ms** (838x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1803 ms | 440 ms | 1716 ms | `ccache`: 351 ms | **1769 ms** (0.97x) | **7.5 ms** (228x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 600 ms | 203 ms | 481 ms | `sccache`: n/a | **281 ms** (1.7x) | **6.7 ms** (72x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6438 ms | 6099 ms | 6438 ms | Gradle `--build-cache`: 5544 ms | — | **11.0 ms** (586x) |

Total archived runs in [`history.json`](history.json): **76**.
