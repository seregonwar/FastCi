# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`65dad75`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,586** (26x) | **23,162** (19x) | **1,310** (1.9x) MB/s | 532 MB/s | 92.2 -> **10.2 us** (9.0x) | 68.4 -> **6.3 ms** (**11x**) | 1x | 23.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,561** (25x) | **7,969** (8.2x) | **739** (1.20x) MB/s | 293 MB/s | 165.9 -> **14.7 us** (11x) | 162.4 -> **13.2 ms** (**12x**) | 1x | 47.0 MiB |
| **Linux x64 (GCC)** | ASM | **7,822** (21x) | **20,407** (16x) | **1,152** (2.0x) MB/s | 1,513 MB/s | 49.5 -> **11.4 us** (4.3x) | 32.7 -> **3.0 ms** (**11x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,578** (47x) | **12,606** (4.1x) | **868** (1.24x) MB/s | 2,254 MB/s | 50.1 -> **5.9 us** (8.4x) | 105.8 -> **2.0 ms** (**54x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,597** (23x) | **15,287** (5.8x) | **1,130** (1.7x) MB/s | 1,163 MB/s | 64.8 -> **14.9 us** (4.3x) | 27.6 -> **5.0 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,037** (21x) | **42,343** (13x) | **1,467** (2.0x) MB/s | 564 MB/s | 83.9 -> **29.2 us** (2.9x) | 419.4 -> **35.7 ms** (**12x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,037 MB/s**, SSE2 `find_byte` **42,343 MB/s**, statcache **83.9 -> 29.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **419.4 ms** to **35.7 ms** (**11.8x faster**, saving **767.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 375 ms | 102 ms | 336 ms | `ccache`: 101 ms | **225 ms** (1.49x) | **2.2 ms** (154x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 51 ms | 137 ms | `sccache`: n/a | **84 ms** (1.6x) | **3.4 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4006 ms | 3753 ms | 4006 ms | Gradle `--build-cache`: 3425 ms | — | **2.0 ms** (1993x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 534 ms | 143 ms | 380 ms | `ccache`: 141 ms | **299 ms** (1.27x) | **4.3 ms** (89x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 240 ms | 107 ms | 242 ms | `sccache`: n/a | **114 ms** (2.1x) | **5.4 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5154 ms | 5060 ms | 5154 ms | Gradle `--build-cache`: 4725 ms | — | **4.6 ms** (1123x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 597 ms | 191 ms | 607 ms | `ccache`: 179 ms | **201 ms** (3.0x) | **1.4 ms** (422x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 222 ms | 85 ms | 220 ms | `sccache`: 209 ms | **95 ms** (2.3x) | **2.6 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5786 ms | 5633 ms | 5786 ms | Gradle `--build-cache`: 5121 ms | — | **1.9 ms** (3127x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 846 ms | 145 ms | 383 ms | `ccache`: 140 ms | **144 ms** (2.7x) | **1.1 ms** (336x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 106 ms | 240 ms | `sccache`: 221 ms | **99 ms** (2.4x) | **1.9 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4995 ms | 4843 ms | 4995 ms | Gradle `--build-cache`: 4673 ms | — | **1.2 ms** (4095x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 699 ms | 170 ms | 691 ms | `ccache`: 256 ms | **423 ms** (1.6x) | **2.3 ms** (295x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 382 ms | 148 ms | 373 ms | `sccache`: 403 ms | **364 ms** (1.02x) | **2.7 ms** (140x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3815 ms | 3663 ms | 3815 ms | Gradle `--build-cache`: 3428 ms | — | **2.9 ms** (1316x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1696 ms | 265 ms | 1727 ms | `ccache`: 350 ms | **1913 ms** (0.90x) | **7.7 ms** (224x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 747 ms | 229 ms | 447 ms | `sccache`: n/a | **291 ms** (1.5x) | **6.5 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6635 ms | 6427 ms | 6635 ms | Gradle `--build-cache`: 6156 ms | — | **11.6 ms** (574x) |

Total archived runs in [`history.json`](history.json): **89**.
