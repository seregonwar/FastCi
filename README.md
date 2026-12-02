# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`f2214a6`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,963** (21x) | **13,875** (14x) | **1,047** (1.8x) MB/s | 337 MB/s | 158.4 -> **2.2 us** (72x) | 110.1 -> **10.1 ms** (**11x**) | 1x | 21.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,270** (24x) | **7,506** (7.7x) | **735** (1.23x) MB/s | 302 MB/s | 153.3 -> **1.2 us** (125x) | 147.0 -> **12.2 ms** (**12x**) | 1x | 58.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,801** (20x) | **34,339** (12x) | **1,232** (2.1x) MB/s | 1,756 MB/s | 39.0 -> **1.3 us** (29x) | 25.5 -> **2.9 ms** (**8.9x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,942** (48x) | **12,619** (4.3x) | **875** (1.24x) MB/s | 2,345 MB/s | 44.2 -> **0.7 us** (67x) | 24.1 -> **2.1 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,536** (26x) | **15,171** (6.3x) | **1,047** (2.1x) MB/s | 787 MB/s | 87.9 -> **2.9 us** (30x) | 47.4 -> **7.6 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,072** (21x) | **43,684** (13x) | **1,463** (2.0x) MB/s | 611 MB/s | 51.9 -> **3.3 us** (16x) | 566.0 -> **28.6 ms** (**20x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.2x -> 20.8x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.2ms -> 10.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,072 MB/s**, SSE2 `find_byte` **43,684 MB/s**, statcache **51.9 -> 3.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **566.0 ms** to **28.6 ms** (**19.8x faster**, saving **1074.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 631 ms | 166 ms | 575 ms | `ccache`: 170 ms | **383 ms** (1.5x) | **3.1 ms** (185x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 212 ms | 80 ms | 212 ms | `sccache`: n/a | **83 ms** (2.6x) | **4.7 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5829 ms | 5880 ms | 5829 ms | Gradle `--build-cache`: 5293 ms | — | **3.5 ms** (1661x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 401 ms | 134 ms | 353 ms | `ccache`: 131 ms | **279 ms** (1.26x) | **3.6 ms** (99x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 103 ms | 231 ms | `sccache`: n/a | **74 ms** (3.1x) | **5.3 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4810 ms | 4755 ms | 4810 ms | Gradle `--build-cache`: 4483 ms | — | **4.0 ms** (1191x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 561 ms | 166 ms | 566 ms | `ccache`: 176 ms | **192 ms** (3.0x) | **1.2 ms** (472x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 206 ms | 77 ms | 216 ms | `sccache`: 200 ms | **60 ms** (3.6x) | **2.5 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5755 ms | 5722 ms | 5755 ms | Gradle `--build-cache`: 5273 ms | — | **1.6 ms** (3597x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 388 ms | 145 ms | 388 ms | `ccache`: 143 ms | **146 ms** (2.6x) | **1.0 ms** (388x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 106 ms | 240 ms | `sccache`: 219 ms | **55 ms** (4.4x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5336 ms | 5302 ms | 5336 ms | Gradle `--build-cache`: 4909 ms | — | **1.2 ms** (4600x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1043 ms | 218 ms | 1010 ms | `ccache`: 348 ms | **441 ms** (2.3x) | **1.5 ms** (669x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 512 ms | 209 ms | 432 ms | `sccache`: 662 ms | **278 ms** (1.6x) | **2.6 ms** (168x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6101 ms | 4431 ms | 6101 ms | Gradle `--build-cache`: 3265 ms | — | **3.0 ms** (2068x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2126 ms | 263 ms | 1710 ms | `ccache`: 408 ms | **1743 ms** (0.98x) | **5.4 ms** (317x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 772 ms | 205 ms | 511 ms | `sccache`: n/a | **180 ms** (2.8x) | **6.2 ms** (82x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6241 ms | 6111 ms | 6241 ms | Gradle `--build-cache`: 5719 ms | — | **10.3 ms** (606x) |

Total archived runs in [`history.json`](history.json): **52**.
