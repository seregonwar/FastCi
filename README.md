# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`50d78c8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,947** (21x) | **16,376** (16x) | **1,044** (1.8x) MB/s | 336 MB/s | 167.5 -> **15.9 us** (11x) | 96.4 -> **10.4 ms** (**9.3x**) | 1x | 22.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,501** (25x) | **7,893** (7.9x) | **739** (1.23x) MB/s | 306 MB/s | 165.5 -> **11.4 us** (14x) | 126.6 -> **11.7 ms** (**11x**) | 1x | 55.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,586** (21x) | **64,223** (17x) | **1,429** (2.0x) MB/s | 2,861 MB/s | 32.1 -> **2.9 us** (11x) | 10.9 -> **1.4 ms** (**7.9x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,118** (48x) | **12,579** (4.3x) | **876** (1.24x) MB/s | 2,212 MB/s | 48.0 -> **4.2 us** (11x) | 19.2 -> **2.1 ms** (**9.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,524** (22x) | **16,690** (5.9x) | **1,222** (1.7x) MB/s | 1,333 MB/s | 61.0 -> **10.1 us** (6.0x) | 31.8 -> **5.0 ms** (**6.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,091** (21x) | **44,759** (26x) | **1,447** (2.0x) MB/s | 606 MB/s | 72.1 -> **19.7 us** (3.7x) | 473.2 -> **36.7 ms** (**13x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.4ms -> 10.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,091 MB/s**, SSE2 `find_byte` **44,759 MB/s**, statcache **72.1 -> 19.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **473.2 ms** to **36.7 ms** (**12.9x faster**, saving **873.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 571 ms | 158 ms | 545 ms | `ccache`: 163 ms · `sccache`: 183 ms | **197 ms** (2.8x) | **3.1 ms** (174x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 200 ms | 75 ms | 198 ms | `sccache`: 190 ms | **132 ms** (1.49x) | **4.8 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5716 ms | 5114 ms | 5716 ms | Gradle `--build-cache`: 5106 ms | — | **3.5 ms** (1652x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 128 ms | 341 ms | `ccache`: 124 ms · `sccache`: 138 ms | **161 ms** (2.1x) | **4.4 ms** (78x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 209 ms | 97 ms | 213 ms | `sccache`: 185 ms | **151 ms** (1.41x) | **5.1 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4409 ms | 4399 ms | 4409 ms | Gradle `--build-cache`: 4082 ms | — | **5.0 ms** (885x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 344 ms | 99 ms | 342 ms | `ccache`: 132 ms · `sccache`: 111 ms | **92 ms** (3.7x) | **0.8 ms** (456x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 53 ms | 146 ms | `sccache`: 134 ms | **81 ms** (1.8x) | **1.6 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4300 ms | 3966 ms | 4300 ms | Gradle `--build-cache`: 3854 ms | — | **0.8 ms** (5181x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 401 ms | 141 ms | 394 ms | `ccache`: 136 ms · `sccache`: 147 ms | **122 ms** (3.2x) | **1.1 ms** (345x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 110 ms | 235 ms | `sccache`: 223 ms | **146 ms** (1.6x) | **1.9 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4863 ms | 4714 ms | 4863 ms | Gradle `--build-cache`: 4383 ms | — | **1.2 ms** (4121x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 653 ms | 161 ms | 628 ms | `ccache`: 247 ms · `sccache`: 239 ms | **260 ms** (2.4x) | **2.4 ms** (258x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 444 ms | 174 ms | 398 ms | `sccache`: 399 ms | **294 ms** (1.35x) | **2.5 ms** (159x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3682 ms | 3569 ms | 3682 ms | Gradle `--build-cache`: 3549 ms | — | **2.8 ms** (1325x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1650 ms | 264 ms | 1668 ms | `ccache`: 349 ms · `sccache`: 1369 ms | **277 ms** (6.0x) | **6.4 ms** (259x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 538 ms | 194 ms | 447 ms | `sccache`: 670 ms | **327 ms** (1.37x) | **6.7 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7348 ms | 7080 ms | 7348 ms | Gradle `--build-cache`: 6916 ms | — | **10.6 ms** (695x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **127**.
