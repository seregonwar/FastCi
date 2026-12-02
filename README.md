# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5507ccb`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,964** (21x) | **16,197** (16x) | **1,048** (1.8x) MB/s | 336 MB/s | 172.3 -> **21.5 us** (8.0x) | 109.1 -> **9.4 ms** (**12x**) | 1x | 23.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,318** (24x) | **7,895** (8.0x) | **734** (1.23x) MB/s | 310 MB/s | 196.9 -> **25.1 us** (7.8x) | 166.9 -> **12.6 ms** (**13x**) | 1x | 51.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,384** (21x) | **62,594** (17x) | **1,470** (2.0x) MB/s | 2,710 MB/s | 32.6 -> **4.2 us** (7.8x) | 17.4 -> **1.4 ms** (**13x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,765** (47x) | **12,357** (4.2x) | **873** (1.23x) MB/s | 2,278 MB/s | 49.7 -> **6.0 us** (8.2x) | 80.7 -> **2.0 ms** (**40x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,290** (23x) | **14,925** (6.5x) | **1,267** (1.6x) MB/s | 886 MB/s | 58.2 -> **13.9 us** (4.2x) | 33.7 -> **4.7 ms** (**7.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,913** (21x) | **27,612** (9.6x) | **1,218** (2.0x) MB/s | 409 MB/s | 152.2 -> **52.3 us** (2.9x) | 468.2 -> **44.0 ms** (**11x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.3ms -> 9.4ms
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 35.8x -> 23.0x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,913 MB/s**, SSE2 `find_byte` **27,612 MB/s**, statcache **152.2 -> 52.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **468.2 ms** to **44.0 ms** (**10.6x faster**, saving **848.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 572 ms | 165 ms | 550 ms | `ccache`: 173 ms | **382 ms** (1.44x) | **3.4 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 198 ms | 75 ms | 198 ms | `sccache`: n/a | **114 ms** (1.7x) | **4.6 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5710 ms | 5539 ms | 5710 ms | Gradle `--build-cache`: 4948 ms | — | **3.5 ms** (1613x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 398 ms | 147 ms | 400 ms | `ccache`: 143 ms | **310 ms** (1.29x) | **4.2 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 250 ms | 113 ms | 248 ms | `sccache`: n/a | **124 ms** (2.0x) | **5.1 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5178 ms | 5228 ms | 5178 ms | Gradle `--build-cache`: 4730 ms | — | **4.6 ms** (1136x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 359 ms | 104 ms | 354 ms | `ccache`: 108 ms | **113 ms** (3.1x) | **0.8 ms** (448x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 156 ms | 55 ms | 150 ms | `sccache`: 133 ms | **73 ms** (2.1x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4336 ms | 3946 ms | 4336 ms | Gradle `--build-cache`: 3895 ms | — | **0.8 ms** (5101x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 447 ms | 142 ms | 365 ms | `ccache`: 134 ms | **142 ms** (2.6x) | **1.1 ms** (320x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 229 ms | 103 ms | 228 ms | `sccache`: 201 ms | **112 ms** (2.0x) | **1.8 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4961 ms | 4808 ms | 4961 ms | Gradle `--build-cache`: 4493 ms | — | **1.2 ms** (4100x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 650 ms | 147 ms | 904 ms | `ccache`: 252 ms | **274 ms** (3.3x) | **2.4 ms** (385x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 446 ms | 179 ms | 511 ms | `sccache`: 1089 ms | **565 ms** (0.91x) | **9.9 ms** (52x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8371 ms | 7909 ms | 8371 ms | Gradle `--build-cache`: 7687 ms | — | **6.2 ms** (1348x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2397 ms | 330 ms | 2367 ms | `ccache`: 563 ms | **2484 ms** (0.95x) | **11.0 ms** (215x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 560 ms | 246 ms | 555 ms | `sccache`: n/a | **331 ms** (1.7x) | **9.6 ms** (58x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8532 ms | 8275 ms | 8532 ms | Gradle `--build-cache`: 7669 ms | — | **16.9 ms** (506x) |

Total archived runs in [`history.json`](history.json): **63**.
