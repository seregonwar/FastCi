# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`db66a89`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,474** (26x) | **23,480** (19x) | **1,295** (1.8x) MB/s | 488 MB/s | 75.2 -> **9.3 us** (8.1x) | 60.0 -> **5.5 ms** (**11x**) | 1x | 20.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,489** (24x) | **7,460** (7.6x) | **735** (1.24x) MB/s | 305 MB/s | 109.5 -> **14.7 us** (7.5x) | 139.9 -> **14.1 ms** (**9.9x**) | 1x | 65.1 MiB |
| **Linux x64 (GCC)** | ASM | **10,657** (21x) | **65,154** (16x) | **1,461** (3.2x) MB/s | 2,708 MB/s | 42.1 -> **7.8 us** (5.4x) | 14.3 -> **2.0 ms** (**7.1x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,364** (47x) | **12,623** (4.1x) | **881** (1.25x) MB/s | 2,431 MB/s | 52.2 -> **8.1 us** (6.4x) | 17.3 -> **2.0 ms** (**8.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,676** (25x) | **8,065** (4.4x) | **592** (0.99x) MB/s | 418 MB/s | 300.2 -> **16.5 us** (18x) | 68.0 -> **7.8 ms** (**8.7x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,130** (21x) | **46,368** (14x) | **1,471** (2.0x) MB/s | 603 MB/s | 72.5 -> **22.5 us** (3.2x) | 359.6 -> **40.0 ms** (**9.0x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 38.0x -> 24.4x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 9.3ms -> 14.1ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 7.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,130 MB/s**, SSE2 `find_byte` **46,368 MB/s**, statcache **72.5 -> 22.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **359.6 ms** to **40.0 ms** (**9.0x faster**, saving **639.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 422 ms | 104 ms | 353 ms | `ccache`: 108 ms · `sccache`: 125 ms | **111 ms** (3.2x) | **2.7 ms** (130x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 51 ms | 140 ms | `sccache`: 126 ms | **52 ms** (2.7x) | **4.1 ms** (34x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4042 ms | 4016 ms | 4042 ms | Gradle `--build-cache`: 3401 ms | — | **2.9 ms** (1409x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 356 ms | 134 ms | 358 ms | `ccache`: 130 ms · `sccache`: 149 ms | **151 ms** (2.4x) | **5.3 ms** (67x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 101 ms | 227 ms | `sccache`: 205 ms | **75 ms** (3.0x) | **5.4 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4873 ms | 4704 ms | 4873 ms | Gradle `--build-cache`: 4478 ms | — | **4.5 ms** (1073x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 123 ms | 363 ms | `ccache`: 131 ms · `sccache`: 144 ms | **105 ms** (3.5x) | **1.3 ms** (284x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 163 ms | 139 ms | 165 ms | `sccache`: 208 ms | **46 ms** (3.6x) | **1.8 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3694 ms | 3705 ms | 3694 ms | Gradle `--build-cache`: 3591 ms | — | **1.4 ms** (2602x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 133 ms | 361 ms | `ccache`: 128 ms · `sccache`: 149 ms | **106 ms** (3.4x) | **1.2 ms** (303x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 103 ms | 230 ms | `sccache`: 195 ms | **47 ms** (4.9x) | **1.8 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4789 ms | 4717 ms | 4789 ms | Gradle `--build-cache`: 4432 ms | — | **1.2 ms** (3958x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1163 ms | 293 ms | 1088 ms | `ccache`: 569 ms · `sccache`: 328 ms | **209 ms** (5.2x) | **2.5 ms** (428x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 538 ms | 220 ms | 560 ms | `sccache`: 727 ms | **164 ms** (3.4x) | **13.7 ms** (41x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7400 ms | 6931 ms | 7400 ms | Gradle `--build-cache`: 5427 ms | — | **3.1 ms** (2357x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1531 ms | 227 ms | 1536 ms | `ccache`: 248 ms · `sccache`: 743 ms | **230 ms** (6.7x) | **3.9 ms** (399x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 393 ms | 169 ms | 418 ms | `sccache`: 491 ms | **158 ms** (2.7x) | **3.4 ms** (123x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6567 ms | 5869 ms | 6567 ms | Gradle `--build-cache`: 5546 ms | — | **5.0 ms** (1303x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **225**.
