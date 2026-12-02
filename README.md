# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8ddbbce`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,471** (21x) | **33,034** (16x) | **1,341** (2.9x) MB/s | 655 MB/s | 100.9 -> **16.6 us** (6.1x) | 96.6 -> **6.7 ms** (**14x**) | 1x | 24.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,283** (24x) | **7,975** (8.0x) | **734** (1.22x) MB/s | 302 MB/s | 185.2 -> **13.7 us** (14x) | 153.0 -> **11.9 ms** (**13x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,421** (21x) | **61,205** (17x) | **1,471** (2.0x) MB/s | 2,620 MB/s | 33.8 -> **4.3 us** (7.9x) | 19.0 -> **1.4 ms** (**14x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,912** (48x) | **12,583** (4.3x) | **875** (1.23x) MB/s | 2,484 MB/s | 50.1 -> **5.9 us** (8.5x) | 21.6 -> **2.1 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,626** (20x) | **16,043** (7.9x) | **939** (2.2x) MB/s | 374 MB/s | 78.2 -> **16.5 us** (4.7x) | 122.3 -> **11.0 ms** (**11x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,001** (21x) | **45,062** (26x) | **1,473** (2.0x) MB/s | 606 MB/s | 87.4 -> **32.4 us** (2.7x) | 411.3 -> **25.8 ms** (**16x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,001 MB/s**, SSE2 `find_byte` **45,062 MB/s**, statcache **87.4 -> 32.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **411.3 ms** to **25.8 ms** (**16.0x faster**, saving **771.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 460 ms | 126 ms | 370 ms | `ccache`: 131 ms · `sccache`: 141 ms | **256 ms** (1.44x) | **2.3 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 167 ms | 64 ms | 169 ms | `sccache`: 162 ms | **105 ms** (1.6x) | **3.3 ms** (51x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3801 ms | 4015 ms | 3801 ms | Gradle `--build-cache`: 3719 ms | — | **2.6 ms** (1479x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 424 ms | 138 ms | 371 ms | `ccache`: 133 ms · `sccache`: 149 ms | **291 ms** (1.27x) | **4.0 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 229 ms | 103 ms | 233 ms | `sccache`: 201 ms | **110 ms** (2.1x) | **4.9 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4774 ms | 4798 ms | 4774 ms | Gradle `--build-cache`: 4408 ms | — | **3.8 ms** (1260x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 352 ms | 107 ms | 355 ms | `ccache`: 109 ms · `sccache`: 122 ms | **111 ms** (3.2x) | **0.8 ms** (461x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 157 ms | 56 ms | 146 ms | `sccache`: 127 ms | **69 ms** (2.1x) | **1.6 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4045 ms | 4221 ms | 4045 ms | Gradle `--build-cache`: 3616 ms | — | **0.8 ms** (4815x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 137 ms | 365 ms | `ccache`: 133 ms · `sccache`: 147 ms | **138 ms** (2.7x) | **1.1 ms** (326x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 104 ms | 233 ms | `sccache`: 212 ms | **126 ms** (1.8x) | **2.1 ms** (113x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5021 ms | 4935 ms | 5021 ms | Gradle `--build-cache`: 4664 ms | — | **1.2 ms** (4082x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1235 ms | 267 ms | 1165 ms | `ccache`: 309 ms · `sccache`: 250 ms | **293 ms** (4.0x) | **2.1 ms** (563x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 466 ms | 155 ms | 375 ms | `sccache`: 448 ms | **364 ms** (1.03x) | **12.6 ms** (30x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6849 ms | 6913 ms | 6849 ms | Gradle `--build-cache`: 3805 ms | — | **2.8 ms** (2464x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1626 ms | 220 ms | 1621 ms | `ccache`: 305 ms · `sccache`: 1162 ms | **373 ms** (4.3x) | **7.2 ms** (225x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 414 ms | 187 ms | 411 ms | `sccache`: 592 ms | **255 ms** (1.6x) | **6.4 ms** (64x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6270 ms | 5949 ms | 6270 ms | Gradle `--build-cache`: 5772 ms | — | **10.9 ms** (575x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **109**.
