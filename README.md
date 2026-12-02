# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ffd98ad`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,454** (26x) | **23,144** (19x) | **1,291** (1.8x) MB/s | 495 MB/s | 132.4 -> **9.9 us** (13x) | 73.3 -> **6.4 ms** (**11x**) | 1x | 21.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,227** (24x) | **7,372** (7.4x) | **732** (1.24x) MB/s | 310 MB/s | 174.0 -> **15.7 us** (11x) | 152.0 -> **13.8 ms** (**11x**) | 1x | 55.6 MiB |
| **Linux x64 (GCC)** | ASM | **7,937** (21x) | **29,384** (14x) | **1,273** (2.2x) MB/s | 1,868 MB/s | 47.4 -> **10.5 us** (4.5x) | 25.0 -> **2.9 ms** (**8.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,737** (52x) | **16,721** (5.5x) | **1,012** (1.25x) MB/s | 3,001 MB/s | 41.1 -> **4.2 us** (9.8x) | 18.7 -> **1.2 ms** (**15x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,873** (26x) | **14,440** (5.8x) | **953** (1.7x) MB/s | 889 MB/s | 100.7 -> **40.6 us** (2.5x) | 46.5 -> **6.7 ms** (**7.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,749** (21x) | **63,224** (15x) | **1,416** (3.1x) MB/s | 772 MB/s | 78.6 -> **20.7 us** (3.8x) | 375.4 -> **22.3 ms** (**17x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,749 MB/s**, SSE2 `find_byte` **63,224 MB/s**, statcache **78.6 -> 20.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **375.4 ms** to **22.3 ms** (**16.9x faster**, saving **706.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 542 ms | 104 ms | 346 ms | `ccache`: 104 ms | **228 ms** (1.5x) | **2.5 ms** (141x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 52 ms | 143 ms | `sccache`: n/a | **86 ms** (1.7x) | **3.4 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3929 ms | 4000 ms | 3929 ms | Gradle `--build-cache`: 3787 ms | — | **2.4 ms** (1610x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 722 ms | 263 ms | 393 ms | `ccache`: 133 ms | **288 ms** (1.36x) | **4.2 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 100 ms | 230 ms | `sccache`: n/a | **140 ms** (1.6x) | **5.0 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5115 ms | 5146 ms | 5115 ms | Gradle `--build-cache`: 4514 ms | — | **4.5 ms** (1124x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 545 ms | 163 ms | 545 ms | `ccache`: 163 ms | **187 ms** (2.9x) | **1.4 ms** (389x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 200 ms | 76 ms | 196 ms | `sccache`: 184 ms | **88 ms** (2.2x) | **2.5 ms** (79x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5519 ms | 5633 ms | 5519 ms | Gradle `--build-cache`: 5102 ms | — | **1.7 ms** (3305x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 244 ms | 85 ms | 240 ms | `ccache`: 85 ms | **88 ms** (2.7x) | **0.7 ms** (334x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 146 ms | 68 ms | 145 ms | `sccache`: 137 ms | **65 ms** (2.2x) | **1.3 ms** (111x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2665 ms | 2735 ms | 2665 ms | Gradle `--build-cache`: 2415 ms | — | **0.8 ms** (3250x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 929 ms | 185 ms | 960 ms | `ccache`: 365 ms | **422 ms** (2.3x) | **2.9 ms** (326x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 685 ms | 239 ms | 625 ms | `sccache`: 583 ms | **409 ms** (1.5x) | **3.0 ms** (210x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6947 ms | 6545 ms | 6947 ms | Gradle `--build-cache`: 5827 ms | — | **37.1 ms** (187x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1429 ms | 231 ms | 1436 ms | `ccache`: 296 ms | **1477 ms** (0.97x) | **5.9 ms** (245x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 426 ms | 193 ms | 421 ms | `sccache`: n/a | **256 ms** (1.6x) | **5.2 ms** (82x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5503 ms | 5306 ms | 5503 ms | Gradle `--build-cache`: 4961 ms | — | **8.0 ms** (687x) |

Total archived runs in [`history.json`](history.json): **80**.
