# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`fe64fc0`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,004** (21x) | **20,384** (18x) | **1,322** (1.8x) MB/s | 466 MB/s | 84.5 -> **15.1 us** (5.6x) | 94.7 -> **6.4 ms** (**15x**) | 1x | 17.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,276** (24x) | **8,113** (8.1x) | **729** (1.24x) MB/s | 302 MB/s | 96.4 -> **14.2 us** (6.8x) | 137.9 -> **11.1 ms** (**12x**) | 1x | 50.5 MiB |
| **Linux x64 (GCC)** | ASM | **8,813** (20x) | **46,617** (13x) | **1,536** (2.1x) MB/s | 2,353 MB/s | 40.9 -> **9.0 us** (4.6x) | 18.2 -> **2.2 ms** (**8.3x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,372** (47x) | **12,572** (4.0x) | **877** (1.25x) MB/s | 2,357 MB/s | 51.7 -> **8.3 us** (6.3x) | 18.1 -> **2.1 ms** (**8.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,326** (22x) | **13,841** (5.0x) | **1,105** (1.9x) MB/s | 789 MB/s | 67.5 -> **12.4 us** (5.5x) | 37.3 -> **6.2 ms** (**6.0x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,990** (21x) | **34,503** (23x) | **1,230** (2.1x) MB/s | 494 MB/s | 104.2 -> **35.0 us** (3.0x) | 418.3 -> **47.5 ms** (**8.8x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,990 MB/s**, SSE2 `find_byte` **34,503 MB/s**, statcache **104.2 -> 35.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **418.3 ms** to **47.5 ms** (**8.8x faster**, saving **741.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 453 ms | 142 ms | 438 ms | `ccache`: 143 ms · `sccache`: 160 ms | **170 ms** (2.6x) | **2.8 ms** (159x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 173 ms | 67 ms | 172 ms | `sccache`: 172 ms | **68 ms** (2.5x) | **3.6 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4499 ms | 4472 ms | 4499 ms | Gradle `--build-cache`: 4072 ms | — | **3.2 ms** (1424x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 584 ms | 144 ms | 388 ms | `ccache`: 141 ms · `sccache`: 152 ms | **176 ms** (2.2x) | **4.3 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 252 ms | 110 ms | 255 ms | `sccache`: 244 ms | **88 ms** (2.9x) | **5.5 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5573 ms | 5261 ms | 5573 ms | Gradle `--build-cache`: 4971 ms | — | **4.6 ms** (1201x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 450 ms | 147 ms | 444 ms | `ccache`: 149 ms · `sccache`: 173 ms | **141 ms** (3.1x) | **1.3 ms** (344x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 183 ms | 69 ms | 182 ms | `sccache`: 179 ms | **50 ms** (3.6x) | **2.1 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4702 ms | 4415 ms | 4702 ms | Gradle `--build-cache`: 4188 ms | — | **1.4 ms** (3265x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 139 ms | 380 ms | `ccache`: 136 ms · `sccache`: 152 ms | **124 ms** (3.1x) | **1.2 ms** (314x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 235 ms | 104 ms | 237 ms | `sccache`: 209 ms | **49 ms** (4.8x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5026 ms | 4816 ms | 5026 ms | Gradle `--build-cache`: 4627 ms | — | **1.2 ms** (4333x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 762 ms | 195 ms | 845 ms | `ccache`: 315 ms · `sccache`: 289 ms | **319 ms** (2.6x) | **2.0 ms** (423x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 392 ms | 183 ms | 405 ms | `sccache`: 724 ms | **146 ms** (2.8x) | **2.7 ms** (150x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6706 ms | 6582 ms | 6706 ms | Gradle `--build-cache`: 7043 ms | — | **6.3 ms** (1066x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2322 ms | 371 ms | 2311 ms | `ccache`: 877 ms · `sccache`: 1028 ms | **666 ms** (3.5x) | **8.9 ms** (259x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 492 ms | 231 ms | 497 ms | `sccache`: 648 ms | **222 ms** (2.2x) | **9.0 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8044 ms | 7981 ms | 8044 ms | Gradle `--build-cache`: 7407 ms | — | **318.6 ms** (25x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **185**.
