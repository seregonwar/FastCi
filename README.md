# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`523cd68`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,209** (26x) | **14,132** (15x) | **1,010** (1.9x) MB/s | 367 MB/s | 95.1 -> **13.2 us** (7.2x) | 109.2 -> **7.6 ms** (**14x**) | 1x | 23.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,424** (24x) | **7,908** (7.9x) | **738** (1.21x) MB/s | 310 MB/s | 102.2 -> **13.7 us** (7.5x) | 127.4 -> **10.2 ms** (**12x**) | 1x | 49.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,851** (21x) | **37,633** (13x) | **1,279** (2.2x) MB/s | 1,831 MB/s | 47.1 -> **9.4 us** (5.0x) | 19.0 -> **2.7 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,869** (53x) | **16,542** (5.5x) | **1,009** (1.24x) MB/s | 2,858 MB/s | 42.7 -> **6.3 us** (6.8x) | 9.5 -> **1.2 ms** (**7.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,295** (21x) | **13,058** (8.0x) | **1,163** (1.6x) MB/s | 694 MB/s | 143.5 -> **13.8 us** (10x) | 50.0 -> **7.0 ms** (**7.2x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,884** (18x) | **44,264** (14x) | **838** (1.37x) MB/s | 500 MB/s | 82.2 -> **21.8 us** (3.8x) | 388.2 -> **33.7 ms** (**12x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 3.7ms -> 7.6ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.9ms -> 7.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,884 MB/s**, SSE2 `find_byte` **44,264 MB/s**, statcache **82.2 -> 21.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **388.2 ms** to **33.7 ms** (**11.5x faster**, saving **709.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 508 ms | 141 ms | 498 ms | `ccache`: 142 ms · `sccache`: 155 ms | **163 ms** (3.0x) | **3.4 ms** (146x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 196 ms | 71 ms | 195 ms | `sccache`: 172 ms | **75 ms** (2.6x) | **4.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5208 ms | 5196 ms | 5208 ms | Gradle `--build-cache`: 5107 ms | — | **3.1 ms** (1674x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 399 ms | 131 ms | 362 ms | `ccache`: 129 ms · `sccache`: 145 ms | **159 ms** (2.3x) | **4.0 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 225 ms | 102 ms | 220 ms | `sccache`: 199 ms | **71 ms** (3.1x) | **4.2 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4746 ms | 4759 ms | 4746 ms | Gradle `--build-cache`: 4428 ms | — | **3.4 ms** (1412x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 560 ms | 166 ms | 570 ms | `ccache`: 172 ms · `sccache`: 192 ms | **160 ms** (3.6x) | **1.5 ms** (390x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 217 ms | 81 ms | 215 ms | `sccache`: 197 ms | **61 ms** (3.5x) | **2.3 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5852 ms | 5895 ms | 5852 ms | Gradle `--build-cache`: 5313 ms | — | **1.7 ms** (3442x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 245 ms | 83 ms | 246 ms | `ccache`: 80 ms · `sccache`: 91 ms | **73 ms** (3.4x) | **0.8 ms** (304x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 153 ms | 72 ms | 148 ms | `sccache`: 134 ms | **32 ms** (4.6x) | **1.3 ms** (117x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2589 ms | 2560 ms | 2589 ms | Gradle `--build-cache`: 2370 ms | — | **0.8 ms** (3158x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 836 ms | 211 ms | 1044 ms | `ccache`: 329 ms · `sccache`: 351 ms | **277 ms** (3.8x) | **5.1 ms** (204x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 457 ms | 177 ms | 436 ms | `sccache`: 445 ms | **221 ms** (2.0x) | **4.8 ms** (92x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5558 ms | 5528 ms | 5558 ms | Gradle `--build-cache`: 5609 ms | — | **7.1 ms** (787x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1871 ms | 249 ms | 1880 ms | `ccache`: 333 ms · `sccache`: 813 ms | **288 ms** (6.5x) | **6.1 ms** (308x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 480 ms | 218 ms | 495 ms | `sccache`: 584 ms | **228 ms** (2.2x) | **6.1 ms** (81x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8246 ms | 7042 ms | 8246 ms | Gradle `--build-cache`: 7861 ms | — | **9.8 ms** (837x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **174**.
