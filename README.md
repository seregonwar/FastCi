# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`89199f4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,036** (21x) | **20,362** (18x) | **1,321** (1.8x) MB/s | 463 MB/s | 92.7 -> **15.8 us** (5.9x) | 87.0 -> **7.0 ms** (**12x**) | 1x | 19.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,375** (24x) | **7,523** (7.6x) | **734** (1.22x) MB/s | 320 MB/s | 99.1 -> **17.2 us** (5.8x) | 136.9 -> **12.0 ms** (**11x**) | 1x | 50.5 MiB |
| **Linux x64 (GCC)** | ASM | **10,742** (21x) | **66,684** (16x) | **1,532** (3.2x) MB/s | 2,721 MB/s | 42.0 -> **7.7 us** (5.5x) | 14.6 -> **2.0 ms** (**7.3x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,987** (46x) | **12,558** (4.0x) | **874** (1.24x) MB/s | 2,346 MB/s | 51.4 -> **8.2 us** (6.3x) | 16.9 -> **1.9 ms** (**8.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,317** (23x) | **13,667** (5.1x) | **696** (1.26x) MB/s | 982 MB/s | 102.7 -> **12.5 us** (8.2x) | 45.5 -> **7.0 ms** (**6.5x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,035** (21x) | **40,802** (14x) | **1,222** (2.1x) MB/s | 486 MB/s | 105.4 -> **34.0 us** (3.1x) | 359.7 -> **46.2 ms** (**7.8x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 28.3ms -> 46.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,035 MB/s**, SSE2 `find_byte` **40,802 MB/s**, statcache **105.4 -> 34.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **359.7 ms** to **46.2 ms** (**7.8x faster**, saving **626.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 594 ms | 144 ms | 442 ms | `ccache`: 172 ms · `sccache`: 163 ms | **170 ms** (2.6x) | **2.7 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 174 ms | 68 ms | 177 ms | `sccache`: 165 ms | **67 ms** (2.6x) | **3.6 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4303 ms | 4273 ms | 4303 ms | Gradle `--build-cache`: 4036 ms | — | **3.1 ms** (1388x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 394 ms | 135 ms | 361 ms | `ccache`: 131 ms · `sccache`: 148 ms | **167 ms** (2.2x) | **4.0 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 248 ms | 112 ms | 249 ms | `sccache`: 227 ms | **80 ms** (3.1x) | **4.7 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5546 ms | 5254 ms | 5546 ms | Gradle `--build-cache`: 4799 ms | — | **4.3 ms** (1293x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 423 ms | 136 ms | 394 ms | `ccache`: 138 ms · `sccache`: 153 ms | **131 ms** (3.0x) | **1.3 ms** (294x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 181 ms | 68 ms | 187 ms | `sccache`: 177 ms | **50 ms** (3.7x) | **1.9 ms** (101x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3913 ms | 3834 ms | 3913 ms | Gradle `--build-cache`: 3565 ms | — | **1.4 ms** (2877x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 135 ms | 361 ms | `ccache`: 130 ms · `sccache`: 146 ms | **124 ms** (2.9x) | **1.2 ms** (309x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 235 ms | 106 ms | 232 ms | `sccache`: 195 ms | **47 ms** (4.9x) | **1.7 ms** (137x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4891 ms | 4763 ms | 4891 ms | Gradle `--build-cache`: 4463 ms | — | **1.3 ms** (3792x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 835 ms | 230 ms | 888 ms | `ccache`: 362 ms · `sccache`: 358 ms | **348 ms** (2.5x) | **3.6 ms** (250x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 698 ms | 318 ms | 691 ms | `sccache`: 574 ms | **264 ms** (2.6x) | **10.8 ms** (64x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6187 ms | 5517 ms | 6187 ms | Gradle `--build-cache`: 5089 ms | — | **8.2 ms** (750x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2330 ms | 274 ms | 2278 ms | `ccache`: 468 ms · `sccache`: 994 ms | **332 ms** (6.9x) | **9.3 ms** (246x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 494 ms | 232 ms | 516 ms | `sccache`: 654 ms | **226 ms** (2.3x) | **9.0 ms** (58x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8167 ms | 8046 ms | 8167 ms | Gradle `--build-cache`: 7447 ms | — | **16.3 ms** (501x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **170**.
