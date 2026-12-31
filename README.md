# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`49c3c2a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,516** (26x) | **23,006** (19x) | **1,306** (1.9x) MB/s | 481 MB/s | 69.2 -> **8.4 us** (8.2x) | 62.0 -> **4.1 ms** (**15x**) | 1x | 15.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,320** (24x) | **7,899** (7.9x) | **735** (1.27x) MB/s | 294 MB/s | 98.3 -> **14.7 us** (6.7x) | 138.2 -> **12.6 ms** (**11x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **8,937** (20x) | **46,754** (13x) | **1,536** (2.1x) MB/s | 2,312 MB/s | 41.2 -> **8.8 us** (4.7x) | 15.6 -> **2.2 ms** (**7.1x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,818** (53x) | **16,760** (5.6x) | **1,003** (1.23x) MB/s | 3,095 MB/s | 42.6 -> **6.8 us** (6.3x) | 10.1 -> **1.2 ms** (**8.4x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,130** (21x) | **10,591** (4.2x) | **1,199** (1.6x) MB/s | 958 MB/s | 56.3 -> **14.8 us** (3.8x) | 30.0 -> **5.0 ms** (**6.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,921** (21x) | **25,120** (9.7x) | **1,216** (2.0x) MB/s | 451 MB/s | 113.6 -> **35.3 us** (3.2x) | 374.7 -> **39.9 ms** (**9.4x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,921 MB/s**, SSE2 `find_byte` **25,120 MB/s**, statcache **113.6 -> 35.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **374.7 ms** to **39.9 ms** (**9.4x faster**, saving **669.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 642 ms | 108 ms | 353 ms | `ccache`: 107 ms · `sccache`: 121 ms | **127 ms** (2.8x) | **2.4 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 152 ms | 56 ms | 150 ms | `sccache`: 134 ms | **54 ms** (2.8x) | **3.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4122 ms | 3743 ms | 4122 ms | Gradle `--build-cache`: 3833 ms | — | **2.3 ms** (1808x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 382 ms | 138 ms | 381 ms | `ccache`: 134 ms · `sccache`: 150 ms | **169 ms** (2.3x) | **3.8 ms** (100x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 243 ms | 110 ms | 244 ms | `sccache`: 216 ms | **77 ms** (3.1x) | **4.8 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5237 ms | 5130 ms | 5237 ms | Gradle `--build-cache`: 4795 ms | — | **4.6 ms** (1141x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 441 ms | 140 ms | 439 ms | `ccache`: 144 ms · `sccache`: 161 ms | **133 ms** (3.3x) | **1.3 ms** (340x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 69 ms | 173 ms | `sccache`: 159 ms | **47 ms** (3.7x) | **2.0 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4539 ms | 4403 ms | 4539 ms | Gradle `--build-cache`: 3952 ms | — | **1.4 ms** (3174x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 245 ms | 84 ms | 246 ms | `ccache`: 79 ms · `sccache`: 90 ms | **74 ms** (3.3x) | **0.8 ms** (311x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 155 ms | 71 ms | 153 ms | `sccache`: 133 ms | **32 ms** (4.7x) | **1.3 ms** (121x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2609 ms | 2618 ms | 2609 ms | Gradle `--build-cache`: 2400 ms | — | **0.8 ms** (3221x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 730 ms | 196 ms | 837 ms | `ccache`: 290 ms · `sccache`: 310 ms | **234 ms** (3.6x) | **2.0 ms** (412x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 424 ms | 168 ms | 385 ms | `sccache`: 429 ms | **168 ms** (2.3x) | **4.3 ms** (90x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3731 ms | 3401 ms | 3731 ms | Gradle `--build-cache`: 5835 ms | — | **8.5 ms** (439x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2318 ms | 281 ms | 2329 ms | `ccache`: 443 ms · `sccache`: 1031 ms | **332 ms** (7.0x) | **9.3 ms** (251x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 544 ms | 247 ms | 555 ms | `sccache`: 701 ms | **240 ms** (2.3x) | **9.7 ms** (58x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8816 ms | 8269 ms | 8816 ms | Gradle `--build-cache`: 7859 ms | — | **16.5 ms** (535x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **188**.
