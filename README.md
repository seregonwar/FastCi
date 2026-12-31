# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c93b21a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,562** (26x) | **18,455** (19x) | **1,021** (1.8x) MB/s | 383 MB/s | 95.2 -> **12.5 us** (7.6x) | 89.7 -> **7.2 ms** (**12x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,502** (25x) | **7,495** (7.5x) | **737** (1.18x) MB/s | 312 MB/s | 95.8 -> **13.9 us** (6.9x) | 138.1 -> **11.7 ms** (**12x**) | 1x | 54.7 MiB |
| **Linux x64 (GCC)** | ASM | **10,190** (20x) | **62,497** (15x) | **1,428** (3.1x) MB/s | 2,556 MB/s | 42.9 -> **8.0 us** (5.4x) | 14.6 -> **2.1 ms** (**7.1x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,819** (48x) | **12,582** (4.0x) | **878** (1.24x) MB/s | 2,382 MB/s | 51.1 -> **8.4 us** (6.1x) | 15.4 -> **1.9 ms** (**8.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,792** (22x) | **15,852** (6.3x) | **785** (1.21x) MB/s | 806 MB/s | 63.7 -> **30.2 us** (2.1x) | 59.3 -> **7.4 ms** (**8.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,561** (21x) | **60,150** (15x) | **1,339** (3.0x) MB/s | 776 MB/s | 64.7 -> **17.6 us** (3.7x) | 425.3 -> **29.3 ms** (**15x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.3ms -> 7.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,561 MB/s**, SSE2 `find_byte` **60,150 MB/s**, statcache **64.7 -> 17.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **425.3 ms** to **29.3 ms** (**14.5x faster**, saving **792.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 611 ms | 146 ms | 491 ms | `ccache`: 138 ms · `sccache`: 151 ms | **159 ms** (3.1x) | **3.8 ms** (130x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 193 ms | 70 ms | 190 ms | `sccache`: 172 ms | **71 ms** (2.7x) | **4.5 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5102 ms | 5160 ms | 5102 ms | Gradle `--build-cache`: 4572 ms | — | **3.0 ms** (1695x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 427 ms | 140 ms | 381 ms | `ccache`: 137 ms · `sccache`: 150 ms | **176 ms** (2.2x) | **5.2 ms** (73x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 106 ms | 233 ms | `sccache`: 219 ms | **80 ms** (2.9x) | **5.1 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5167 ms | 5002 ms | 5167 ms | Gradle `--build-cache`: 4695 ms | — | **4.4 ms** (1177x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 404 ms | 134 ms | 392 ms | `ccache`: 138 ms · `sccache`: 150 ms | **128 ms** (3.1x) | **1.2 ms** (316x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 179 ms | 68 ms | 185 ms | `sccache`: 175 ms | **50 ms** (3.7x) | **1.9 ms** (99x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4403 ms | 4078 ms | 4403 ms | Gradle `--build-cache`: 3728 ms | — | **1.4 ms** (3123x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 363 ms | 137 ms | 364 ms | `ccache`: 131 ms · `sccache`: 146 ms | **121 ms** (3.0x) | **1.1 ms** (320x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 105 ms | 230 ms | `sccache`: 201 ms | **48 ms** (4.8x) | **1.7 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4924 ms | 4787 ms | 4924 ms | Gradle `--build-cache`: 4551 ms | — | **1.2 ms** (4070x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 949 ms | 185 ms | 779 ms | `ccache`: 364 ms · `sccache`: 344 ms | **283 ms** (2.8x) | **2.5 ms** (313x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 611 ms | 215 ms | 713 ms | `sccache`: 686 ms | **267 ms** (2.7x) | **5.7 ms** (125x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6905 ms | 6233 ms | 6905 ms | Gradle `--build-cache`: 5611 ms | — | **7.2 ms** (963x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1780 ms | 229 ms | 3124 ms | `ccache`: 439 ms · `sccache`: 670 ms | **212 ms** (15x) | **4.7 ms** (669x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 397 ms | 168 ms | 382 ms | `sccache`: 504 ms | **159 ms** (2.4x) | **4.9 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4917 ms | 4943 ms | 4917 ms | Gradle `--build-cache`: 4685 ms | — | **7.7 ms** (635x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **180**.
