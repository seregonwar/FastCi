# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5a873b0`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,613** (26x) | **23,480** (19x) | **1,302** (1.8x) MB/s | 527 MB/s | 84.8 -> **0.8 us** (100x) | 59.9 -> **6.3 ms** (**9.5x**) | 1x | 26.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,648** (25x) | **8,012** (8.1x) | **738** (1.20x) MB/s | 293 MB/s | 157.7 -> **1.6 us** (101x) | 150.7 -> **12.4 ms** (**12x**) | 1x | 55.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,940** (21x) | **42,736** (15x) | **1,283** (2.1x) MB/s | 1,929 MB/s | 38.8 -> **1.3 us** (29x) | 24.8 -> **2.7 ms** (**9.0x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,011** (46x) | **12,586** (4.3x) | **867** (1.22x) MB/s | 2,026 MB/s | 45.9 -> **0.7 us** (68x) | 29.6 -> **2.0 ms** (**15x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,934** (24x) | **15,038** (7.7x) | **647** (1.23x) MB/s | 470 MB/s | 106.1 -> **1.2 us** (92x) | 123.2 -> **7.8 ms** (**16x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,612** (20x) | **28,005** (8.7x) | **1,199** (1.9x) MB/s | 432 MB/s | 73.9 -> **4.6 us** (16x) | 385.0 -> **42.0 ms** (**9.2x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 34.0x -> 23.7x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 28.4ms -> 42.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,612 MB/s**, SSE2 `find_byte` **28,005 MB/s**, statcache **73.9 -> 4.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **385.0 ms** to **42.0 ms** (**9.2x faster**, saving **686.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 649 ms | 91 ms | 333 ms | `ccache`: 94 ms | **103 ms** (3.2x) | **2.0 ms** (170x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 49 ms | 134 ms | `sccache`: n/a | **59 ms** (2.3x) | **3.2 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3985 ms | 3483 ms | 3985 ms | Gradle `--build-cache`: 3528 ms | — | **2.3 ms** (1763x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 375 ms | 143 ms | 374 ms | `ccache`: 144 ms | **172 ms** (2.2x) | **3.7 ms** (102x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 105 ms | 237 ms | `sccache`: n/a | **76 ms** (3.1x) | **4.2 ms** (56x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5086 ms | 5008 ms | 5086 ms | Gradle `--build-cache`: 4721 ms | — | **3.9 ms** (1294x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 546 ms | 160 ms | 552 ms | `ccache`: 164 ms | **149 ms** (3.7x) | **1.2 ms** (476x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 200 ms | 73 ms | 196 ms | `sccache`: 180 ms | **59 ms** (3.3x) | **2.4 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5664 ms | 5286 ms | 5664 ms | Gradle `--build-cache`: 4859 ms | — | **1.5 ms** (3726x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 392 ms | 145 ms | 394 ms | `ccache`: 144 ms | **133 ms** (3.0x) | **1.1 ms** (362x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 247 ms | 111 ms | 245 ms | `sccache`: 217 ms | **56 ms** (4.3x) | **1.8 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5357 ms | 5116 ms | 5357 ms | Gradle `--build-cache`: 4732 ms | — | **1.1 ms** (4826x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 2153 ms | 343 ms | 2052 ms | `ccache`: 820 ms | **633 ms** (3.2x) | **2.6 ms** (777x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 860 ms | 325 ms | 1160 ms | `sccache`: 773 ms | **307 ms** (3.8x) | **5.2 ms** (221x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7996 ms | 6166 ms | 7996 ms | Gradle `--build-cache`: 5851 ms | — | **8.2 ms** (974x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2272 ms | 313 ms | 2259 ms | `ccache`: 430 ms | **2330 ms** (0.97x) | **6.9 ms** (329x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 565 ms | 268 ms | 566 ms | `sccache`: n/a | **214 ms** (2.6x) | **7.7 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8406 ms | 8068 ms | 8406 ms | Gradle `--build-cache`: 7647 ms | — | **12.4 ms** (677x) |

Total archived runs in [`history.json`](history.json): **25**.
