# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`093d8f5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,489** (26x) | **23,108** (19x) | **1,279** (1.8x) MB/s | 474 MB/s | 88.2 -> **10.3 us** (8.5x) | 73.3 -> **6.2 ms** (**12x**) | 1x | 23.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,422** (24x) | **7,983** (8.2x) | **741** (1.20x) MB/s | 346 MB/s | 160.5 -> **14.0 us** (11x) | 138.8 -> **13.6 ms** (**10x**) | 1x | 47.4 MiB |
| **Linux x64 (GCC)** | ASM | **7,846** (20x) | **37,593** (13x) | **1,266** (2.1x) MB/s | 1,768 MB/s | 48.2 -> **10.4 us** (4.6x) | 29.3 -> **2.9 ms** (**10x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,403** (49x) | **12,672** (4.3x) | **876** (1.25x) MB/s | 2,436 MB/s | 49.2 -> **6.1 us** (8.1x) | 19.4 -> **1.9 ms** (**10.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,918** (23x) | **8,621** (6.5x) | **768** (1.16x) MB/s | 600 MB/s | 67.0 -> **16.8 us** (4.0x) | 62.0 -> **12.4 ms** (**5.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,126** (21x) | **35,492** (14x) | **1,226** (2.1x) MB/s | 491 MB/s | 125.6 -> **51.1 us** (2.5x) | 372.4 -> **38.9 ms** (**9.6x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 7.4ms -> 12.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 24.8ms -> 38.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,126 MB/s**, SSE2 `find_byte` **35,492 MB/s**, statcache **125.6 -> 51.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **372.4 ms** to **38.9 ms** (**9.6x faster**, saving **667.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 525 ms | 109 ms | 358 ms | `ccache`: 108 ms | **238 ms** (1.5x) | **2.7 ms** (133x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 155 ms | 57 ms | 153 ms | `sccache`: n/a | **91 ms** (1.7x) | **3.4 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3921 ms | 3818 ms | 3921 ms | Gradle `--build-cache`: 3835 ms | — | **2.4 ms** (1634x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 355 ms | 133 ms | 348 ms | `ccache`: 130 ms | **276 ms** (1.26x) | **3.9 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 213 ms | 97 ms | 214 ms | `sccache`: n/a | **114 ms** (1.9x) | **4.7 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4638 ms | 4629 ms | 4638 ms | Gradle `--build-cache`: 4234 ms | — | **3.9 ms** (1202x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 554 ms | 163 ms | 567 ms | `ccache`: 174 ms | **192 ms** (3.0x) | **1.4 ms** (394x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 201 ms | 75 ms | 205 ms | `sccache`: 192 ms | **92 ms** (2.2x) | **2.6 ms** (79x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5605 ms | 5344 ms | 5605 ms | Gradle `--build-cache`: 4898 ms | — | **1.7 ms** (3356x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 139 ms | 365 ms | `ccache`: 135 ms | **141 ms** (2.6x) | **1.1 ms** (332x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 223 ms | 99 ms | 219 ms | `sccache`: 191 ms | **100 ms** (2.2x) | **1.7 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4721 ms | 4702 ms | 4721 ms | Gradle `--build-cache`: 4331 ms | — | **1.1 ms** (4105x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1134 ms | 232 ms | 977 ms | `ccache`: 442 ms | **379 ms** (2.6x) | **2.6 ms** (371x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 796 ms | 282 ms | 747 ms | `sccache`: 755 ms | **508 ms** (1.47x) | **6.0 ms** (125x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8818 ms | 8278 ms | 8818 ms | Gradle `--build-cache`: 8193 ms | — | **3.9 ms** (2255x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2223 ms | 289 ms | 2236 ms | `ccache`: 411 ms | **2317 ms** (0.96x) | **11.0 ms** (204x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 491 ms | 225 ms | 492 ms | `sccache`: n/a | **292 ms** (1.7x) | **9.0 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 10702 ms | 7828 ms | 10702 ms | Gradle `--build-cache`: 7222 ms | — | **16.1 ms** (665x) |

Total archived runs in [`history.json`](history.json): **59**.
