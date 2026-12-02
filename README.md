# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a136a66`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,262** (21x) | **31,771** (16x) | **1,317** (2.9x) MB/s | 652 MB/s | 105.9 -> **17.3 us** (6.1x) | 80.9 -> **7.3 ms** (**11x**) | 1x | 24.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,287** (24x) | **7,851** (8.1x) | **731** (1.19x) MB/s | 320 MB/s | 170.9 -> **15.1 us** (11x) | 148.3 -> **12.3 ms** (**12x**) | 1x | 48.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,766** (20x) | **42,704** (18x) | **1,275** (2.2x) MB/s | 1,822 MB/s | 49.1 -> **10.5 us** (4.7x) | 19.4 -> **3.0 ms** (**6.4x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,482** (47x) | **12,619** (4.0x) | **878** (1.24x) MB/s | 2,419 MB/s | 50.0 -> **6.0 us** (8.3x) | 16.0 -> **2.0 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,558** (19x) | **12,410** (5.3x) | **1,050** (1.6x) MB/s | 920 MB/s | 66.8 -> **17.7 us** (3.8x) | 39.5 -> **5.5 ms** (**7.2x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,209** (21x) | **45,889** (26x) | **1,461** (2.0x) MB/s | 599 MB/s | 87.8 -> **33.0 us** (2.7x) | 673.3 -> **37.1 ms** (**18x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,209 MB/s**, SSE2 `find_byte` **45,889 MB/s**, statcache **87.8 -> 33.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **673.3 ms** to **37.1 ms** (**18.1x faster**, saving **1272.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 400 ms | 135 ms | 387 ms | `ccache`: 171 ms · `sccache`: 149 ms | **289 ms** (1.34x) | **2.8 ms** (139x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 194 ms | 71 ms | 207 ms | `sccache`: 188 ms | **133 ms** (1.6x) | **3.7 ms** (55x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4494 ms | 4274 ms | 4494 ms | Gradle `--build-cache`: 3592 ms | — | **2.5 ms** (1776x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 613 ms | 136 ms | 377 ms | `ccache`: 133 ms · `sccache`: 149 ms | **286 ms** (1.32x) | **4.5 ms** (84x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 237 ms | 105 ms | 236 ms | `sccache`: 211 ms | **161 ms** (1.46x) | **5.1 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4979 ms | 5073 ms | 4979 ms | Gradle `--build-cache`: 4847 ms | — | **4.4 ms** (1121x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 575 ms | 168 ms | 589 ms | `ccache`: 168 ms · `sccache`: 188 ms | **187 ms** (3.1x) | **1.4 ms** (412x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 208 ms | 76 ms | 239 ms | `sccache`: 195 ms | **115 ms** (2.1x) | **2.7 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5817 ms | 5766 ms | 5817 ms | Gradle `--build-cache`: 5158 ms | — | **1.8 ms** (3250x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 136 ms | 365 ms | `ccache`: 132 ms · `sccache`: 149 ms | **135 ms** (2.7x) | **1.1 ms** (328x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 227 ms | 100 ms | 233 ms | `sccache`: 202 ms | **131 ms** (1.8x) | **1.8 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4894 ms | 4859 ms | 4894 ms | Gradle `--build-cache`: 4506 ms | — | **1.2 ms** (3979x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 729 ms | 190 ms | 734 ms | `ccache`: 293 ms · `sccache`: 374 ms | **634 ms** (1.16x) | **2.3 ms** (315x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 543 ms | 196 ms | 508 ms | `sccache`: 650 ms | **510 ms** (1.00x) | **3.0 ms** (168x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4892 ms | 4839 ms | 4892 ms | Gradle `--build-cache`: 6728 ms | — | **5.4 ms** (909x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1655 ms | 257 ms | 1625 ms | `ccache`: 314 ms · `sccache`: 1206 ms | **360 ms** (4.5x) | **8.3 ms** (196x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 430 ms | 253 ms | 516 ms | `sccache`: 631 ms | **327 ms** (1.6x) | **7.0 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6508 ms | 6299 ms | 6508 ms | Gradle `--build-cache`: 5818 ms | — | **11.8 ms** (552x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **115**.
