# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`aecf0fc`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,588** (24x) | **16,068** (15x) | **1,046** (1.7x) MB/s | 384 MB/s | 92.4 -> **13.2 us** (7.0x) | 77.8 -> **6.9 ms** (**11x**) | 1x | 18.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,309** (24x) | **7,539** (7.4x) | **733** (1.21x) MB/s | 307 MB/s | 102.3 -> **18.2 us** (5.6x) | 147.4 -> **12.9 ms** (**11x**) | 1x | 53.4 MiB |
| **Linux x64 (GCC)** | ASM | **6,909** (20x) | **35,063** (13x) | **1,190** (2.1x) MB/s | 1,736 MB/s | 54.7 -> **11.5 us** (4.7x) | 18.1 -> **2.8 ms** (**6.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,773** (53x) | **16,591** (5.6x) | **1,010** (1.24x) MB/s | 2,805 MB/s | 43.1 -> **6.4 us** (6.8x) | 10.2 -> **1.2 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,792** (21x) | **17,595** (5.8x) | **1,241** (1.6x) MB/s | 1,922 MB/s | 53.6 -> **13.1 us** (4.1x) | 25.6 -> **4.4 ms** (**5.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,187** (21x) | **45,767** (26x) | **1,464** (2.0x) MB/s | 587 MB/s | 71.5 -> **21.9 us** (3.3x) | 553.5 -> **33.8 ms** (**16x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,187 MB/s**, SSE2 `find_byte` **45,767 MB/s**, statcache **71.5 -> 21.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **553.5 ms** to **33.8 ms** (**16.4x faster**, saving **1039.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 530 ms | 130 ms | 505 ms | `ccache`: 135 ms · `sccache`: 152 ms | **165 ms** (3.1x) | **2.7 ms** (185x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 175 ms | 63 ms | 177 ms | `sccache`: 149 ms | **63 ms** (2.8x) | **3.9 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5575 ms | 5066 ms | 5575 ms | Gradle `--build-cache`: 4689 ms | — | **2.9 ms** (1949x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 531 ms | 143 ms | 398 ms | `ccache`: 137 ms · `sccache`: 156 ms | **175 ms** (2.3x) | **4.2 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 246 ms | 107 ms | 245 ms | `sccache`: 222 ms | **82 ms** (3.0x) | **4.9 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5407 ms | 5300 ms | 5407 ms | Gradle `--build-cache`: 4917 ms | — | **4.0 ms** (1369x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 572 ms | 179 ms | 560 ms | `ccache`: 181 ms · `sccache`: 200 ms | **175 ms** (3.2x) | **1.6 ms** (348x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 218 ms | 83 ms | 218 ms | `sccache`: 208 ms | **60 ms** (3.6x) | **2.5 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5667 ms | 5626 ms | 5667 ms | Gradle `--build-cache`: 5004 ms | — | **1.8 ms** (3131x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 256 ms | 89 ms | 254 ms | `ccache`: 84 ms · `sccache`: 94 ms | **78 ms** (3.2x) | **0.8 ms** (306x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 158 ms | 79 ms | 160 ms | `sccache`: 141 ms | **33 ms** (4.9x) | **1.2 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2726 ms | 2702 ms | 2726 ms | Gradle `--build-cache`: 2496 ms | — | **0.8 ms** (3366x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 520 ms | 124 ms | 545 ms | `ccache`: 267 ms · `sccache`: 191 ms | **182 ms** (3.0x) | **2.0 ms** (278x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 343 ms | 136 ms | 349 ms | `sccache`: 386 ms | **126 ms** (2.8x) | **2.2 ms** (159x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2891 ms | 2933 ms | 2891 ms | Gradle `--build-cache`: 3089 ms | — | **2.6 ms** (1125x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1606 ms | 221 ms | 1605 ms | `ccache`: 310 ms · `sccache`: 756 ms | **266 ms** (6.0x) | **6.1 ms** (265x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 417 ms | 187 ms | 410 ms | `sccache`: 516 ms | **167 ms** (2.5x) | **6.0 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5837 ms | 5834 ms | 5837 ms | Gradle `--build-cache`: 5379 ms | — | **10.0 ms** (584x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **192**.
