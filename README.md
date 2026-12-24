# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`84c6a8b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,611** (26x) | **23,562** (19x) | **1,318** (1.9x) MB/s | 503 MB/s | 69.8 -> **8.5 us** (8.3x) | 56.6 -> **3.3 ms** (**17x**) | 1x | 16.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,514** (25x) | **7,801** (7.9x) | **737** (1.27x) MB/s | 311 MB/s | 100.6 -> **17.4 us** (5.8x) | 135.6 -> **13.9 ms** (**9.8x**) | 1x | 55.2 MiB |
| **Linux x64 (GCC)** | ASM | **8,818** (20x) | **46,471** (13x) | **1,532** (2.1x) MB/s | 2,257 MB/s | 41.2 -> **9.3 us** (4.5x) | 15.0 -> **2.2 ms** (**6.9x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,587** (47x) | **12,566** (4.0x) | **871** (1.23x) MB/s | 2,415 MB/s | 52.3 -> **8.2 us** (6.4x) | 15.2 -> **1.9 ms** (**8.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,495** (22x) | **14,151** (5.5x) | **1,125** (1.9x) MB/s | 1,055 MB/s | 61.1 -> **13.5 us** (4.5x) | 28.0 -> **5.0 ms** (**5.6x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,943** (21x) | **38,511** (13x) | **1,206** (2.0x) MB/s | 482 MB/s | 106.2 -> **34.1 us** (3.1x) | 506.4 -> **42.2 ms** (**12x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,943 MB/s**, SSE2 `find_byte` **38,511 MB/s**, statcache **106.2 -> 34.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **506.4 ms** to **42.2 ms** (**12.0x faster**, saving **928.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 372 ms | 92 ms | 328 ms | `ccache`: 88 ms · `sccache`: 102 ms | **104 ms** (3.2x) | **2.0 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 133 ms | 45 ms | 125 ms | `sccache`: 106 ms | **44 ms** (2.9x) | **3.2 ms** (38x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4003 ms | 3899 ms | 4003 ms | Gradle `--build-cache`: 3369 ms | — | **2.2 ms** (1795x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 139 ms | 376 ms | `ccache`: 136 ms · `sccache`: 148 ms | **169 ms** (2.2x) | **5.0 ms** (76x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 106 ms | 235 ms | `sccache`: 207 ms | **74 ms** (3.2x) | **5.1 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4910 ms | 4778 ms | 4910 ms | Gradle `--build-cache`: 4581 ms | — | **3.7 ms** (1320x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 456 ms | 151 ms | 465 ms | `ccache`: 154 ms · `sccache`: 169 ms | **142 ms** (3.3x) | **1.4 ms** (335x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 192 ms | 71 ms | 189 ms | `sccache`: 181 ms | **55 ms** (3.4x) | **2.1 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4891 ms | 4728 ms | 4891 ms | Gradle `--build-cache`: 4439 ms | — | **1.6 ms** (3057x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 136 ms | 372 ms | `ccache`: 134 ms · `sccache`: 152 ms | **125 ms** (3.0x) | **1.2 ms** (321x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 102 ms | 233 ms | `sccache`: 205 ms | **47 ms** (5.0x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4969 ms | 4835 ms | 4969 ms | Gradle `--build-cache`: 4478 ms | — | **1.2 ms** (4211x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 760 ms | 165 ms | 708 ms | `ccache`: 319 ms · `sccache`: 434 ms | **280 ms** (2.5x) | **2.8 ms** (250x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 588 ms | 214 ms | 504 ms | `sccache`: 432 ms | **150 ms** (3.4x) | **2.8 ms** (180x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5155 ms | 4475 ms | 5155 ms | Gradle `--build-cache`: 3841 ms | — | **3.1 ms** (1674x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2268 ms | 317 ms | 2242 ms | `ccache`: 409 ms · `sccache`: 975 ms | **341 ms** (6.6x) | **9.2 ms** (243x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 549 ms | 243 ms | 551 ms | `sccache`: 659 ms | **218 ms** (2.5x) | **9.4 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8122 ms | 7962 ms | 8122 ms | Gradle `--build-cache`: 7286 ms | — | **18.9 ms** (429x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **165**.
