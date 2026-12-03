# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1a88c19`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,036** (21x) | **20,357** (18x) | **1,327** (1.8x) MB/s | 452 MB/s | 128.3 -> **18.7 us** (6.9x) | 90.5 -> **9.0 ms** (**10x**) | 1x | 23.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,593** (25x) | **7,792** (7.8x) | **734** (1.26x) MB/s | 305 MB/s | 175.7 -> **17.0 us** (10x) | 136.9 -> **12.0 ms** (**11x**) | 1x | 56.8 MiB |
| **Linux x64 (GCC)** | ASM | **6,934** (20x) | **36,170** (13x) | **1,187** (2.1x) MB/s | 1,793 MB/s | 54.6 -> **13.9 us** (3.9x) | 18.7 -> **3.1 ms** (**6.1x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,640** (47x) | **12,525** (4.2x) | **876** (1.24x) MB/s | 2,368 MB/s | 50.3 -> **6.1 us** (8.2x) | 15.4 -> **2.0 ms** (**7.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,455** (25x) | **9,796** (4.3x) | **831** (1.37x) MB/s | 550 MB/s | 73.0 -> **18.4 us** (4.0x) | 59.7 -> **8.6 ms** (**7.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,205** (21x) | **46,674** (27x) | **1,473** (2.0x) MB/s | 612 MB/s | 84.5 -> **32.7 us** (2.6x) | 714.9 -> **32.1 ms** (**22x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.2ms -> 9.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,205 MB/s**, SSE2 `find_byte` **46,674 MB/s**, statcache **84.5 -> 32.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **714.9 ms** to **32.1 ms** (**22.2x faster**, saving **1365.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 456 ms | 142 ms | 440 ms | `ccache`: 143 ms · `sccache`: 207 ms | **312 ms** (1.41x) | **3.4 ms** (128x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 175 ms | 67 ms | 175 ms | `sccache`: 160 ms | **118 ms** (1.48x) | **4.2 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4649 ms | 4047 ms | 4649 ms | Gradle `--build-cache`: 3961 ms | — | **3.2 ms** (1462x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 791 ms | 141 ms | 373 ms | `ccache`: 137 ms · `sccache`: 156 ms | **291 ms** (1.28x) | **4.5 ms** (84x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 107 ms | 234 ms | `sccache`: 200 ms | **162 ms** (1.45x) | **5.2 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5193 ms | 4871 ms | 5193 ms | Gradle `--build-cache`: 4502 ms | — | **3.8 ms** (1356x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 565 ms | 183 ms | 562 ms | `ccache`: 181 ms · `sccache`: 202 ms | **203 ms** (2.8x) | **1.6 ms** (362x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 224 ms | 83 ms | 224 ms | `sccache`: 209 ms | **125 ms** (1.8x) | **2.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5726 ms | 5482 ms | 5726 ms | Gradle `--build-cache`: 4982 ms | — | **1.9 ms** (2998x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 138 ms | 371 ms | `ccache`: 136 ms · `sccache`: 151 ms | **143 ms** (2.6x) | **1.1 ms** (323x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 233 ms | 103 ms | 226 ms | `sccache`: 205 ms | **133 ms** (1.7x) | **1.8 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4987 ms | 4934 ms | 4987 ms | Gradle `--build-cache`: 4558 ms | — | **1.3 ms** (3927x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 990 ms | 238 ms | 1018 ms | `ccache`: 361 ms · `sccache`: 297 ms | **307 ms** (3.3x) | **2.2 ms** (463x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 537 ms | 169 ms | 464 ms | `sccache`: 490 ms | **434 ms** (1.07x) | **3.3 ms** (139x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5643 ms | 6581 ms | 5643 ms | Gradle `--build-cache`: 4799 ms | — | **6.6 ms** (850x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1650 ms | 341 ms | 1677 ms | `ccache`: 524 ms · `sccache`: 1287 ms | **360 ms** (4.7x) | **7.7 ms** (219x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 476 ms | 204 ms | 452 ms | `sccache`: 677 ms | **356 ms** (1.27x) | **7.3 ms** (61x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6460 ms | 6198 ms | 6460 ms | Gradle `--build-cache`: 6003 ms | — | **11.7 ms** (551x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **124**.
