# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b0035e6`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,988** (21x) | **13,790** (14x) | **1,054** (1.8x) MB/s | 344 MB/s | 104.8 -> **18.1 us** (5.8x) | 92.9 -> **9.4 ms** (**9.9x**) | 1x | 23.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,380** (24x) | **7,770** (7.8x) | **736** (1.26x) MB/s | 292 MB/s | 107.5 -> **16.9 us** (6.4x) | 154.3 -> **14.5 ms** (**11x**) | 1x | 62.9 MiB |
| **Linux x64 (GCC)** | ASM | **8,949** (20x) | **45,226** (13x) | **1,539** (2.1x) MB/s | 2,265 MB/s | 41.4 -> **9.4 us** (4.4x) | 15.3 -> **2.3 ms** (**6.6x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,334** (47x) | **12,572** (4.2x) | **878** (1.24x) MB/s | 2,348 MB/s | 52.2 -> **8.2 us** (6.4x) | 16.1 -> **2.0 ms** (**8.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,096** (22x) | **15,544** (6.7x) | **1,122** (1.7x) MB/s | 1,244 MB/s | 59.9 -> **16.4 us** (3.6x) | 30.3 -> **4.8 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,662** (18x) | **41,899** (15x) | **1,114** (1.9x) MB/s | 484 MB/s | 83.0 -> **22.2 us** (3.7x) | 527.7 -> **35.5 ms** (**15x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.3ms -> 9.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 22.8ms -> 35.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,662 MB/s**, SSE2 `find_byte` **41,899 MB/s**, statcache **83.0 -> 22.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **527.7 ms** to **35.5 ms** (**14.9x faster**, saving **984.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 563 ms | 160 ms | 548 ms | `ccache`: 163 ms · `sccache`: 184 ms | **184 ms** (3.0x) | **5.0 ms** (110x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 201 ms | 76 ms | 203 ms | `sccache`: 191 ms | **80 ms** (2.5x) | **5.5 ms** (37x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5980 ms | 5761 ms | 5980 ms | Gradle `--build-cache`: 4985 ms | — | **4.3 ms** (1404x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 660 ms | 142 ms | 377 ms | `ccache`: 146 ms · `sccache`: 155 ms | **164 ms** (2.3x) | **5.0 ms** (75x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 108 ms | 239 ms | `sccache`: 218 ms | **78 ms** (3.1x) | **5.5 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5404 ms | 5293 ms | 5404 ms | Gradle `--build-cache`: 4889 ms | — | **4.6 ms** (1177x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 441 ms | 150 ms | 451 ms | `ccache`: 145 ms · `sccache`: 163 ms | **122 ms** (3.7x) | **1.3 ms** (344x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 181 ms | 68 ms | 177 ms | `sccache`: 160 ms | **47 ms** (3.7x) | **2.0 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4237 ms | 4227 ms | 4237 ms | Gradle `--build-cache`: 4134 ms | — | **1.5 ms** (2788x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 138 ms | 375 ms | `ccache`: 133 ms · `sccache`: 146 ms | **106 ms** (3.5x) | **1.2 ms** (310x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 102 ms | 225 ms | `sccache`: 212 ms | **50 ms** (4.5x) | **1.8 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4743 ms | 4689 ms | 4743 ms | Gradle `--build-cache`: 4368 ms | — | **1.2 ms** (3986x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 620 ms | 139 ms | 727 ms | `ccache`: 357 ms · `sccache`: 204 ms | **243 ms** (3.0x) | **4.9 ms** (149x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 402 ms | 150 ms | 391 ms | `sccache`: 400 ms | **145 ms** (2.7x) | **2.6 ms** (152x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6661 ms | 7339 ms | 6661 ms | Gradle `--build-cache`: 6350 ms | — | **27.2 ms** (245x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1868 ms | 240 ms | 1882 ms | `ccache`: 319 ms · `sccache`: 828 ms | **256 ms** (7.3x) | **3.9 ms** (483x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 452 ms | 207 ms | 453 ms | `sccache`: 566 ms | **176 ms** (2.6x) | **3.7 ms** (122x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7381 ms | 7243 ms | 7381 ms | Gradle `--build-cache`: 7734 ms | — | **5.0 ms** (1479x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **217**.
