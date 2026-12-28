# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`d31df49`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,006** (21x) | **19,957** (17x) | **1,329** (1.8x) MB/s | 422 MB/s | 90.9 -> **15.9 us** (5.7x) | 102.9 -> **7.1 ms** (**14x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,613** (25x) | **7,893** (7.9x) | **738** (1.20x) MB/s | 300 MB/s | 96.7 -> **17.0 us** (5.7x) | 139.0 -> **13.1 ms** (**11x**) | 1x | 51.8 MiB |
| **Linux x64 (GCC)** | ASM | **10,937** (20x) | **68,479** (16x) | **1,533** (3.2x) MB/s | 2,863 MB/s | 40.4 -> **7.5 us** (5.4x) | 13.5 -> **1.9 ms** (**7.2x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,849** (48x) | **12,493** (4.0x) | **876** (1.25x) MB/s | 2,423 MB/s | 51.9 -> **8.2 us** (6.3x) | 16.5 -> **1.9 ms** (**8.9x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,659** (20x) | **15,424** (6.0x) | **1,090** (1.6x) MB/s | 1,145 MB/s | 60.4 -> **13.0 us** (4.7x) | 43.7 -> **7.2 ms** (**6.1x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,178** (21x) | **45,819** (13x) | **1,424** (2.0x) MB/s | 609 MB/s | 73.7 -> **21.9 us** (3.4x) | 479.0 -> **29.1 ms** (**16x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.9x -> 20.7x
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.2ms -> 7.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,178 MB/s**, SSE2 `find_byte` **45,819 MB/s**, statcache **73.7 -> 21.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **479.0 ms** to **29.1 ms** (**16.4x faster**, saving **899.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 603 ms | 145 ms | 453 ms | `ccache`: 155 ms · `sccache`: 164 ms | **174 ms** (2.6x) | **2.8 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 178 ms | 68 ms | 178 ms | `sccache`: 170 ms | **69 ms** (2.6x) | **3.6 ms** (50x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4736 ms | 4525 ms | 4736 ms | Gradle `--build-cache`: 4132 ms | — | **3.2 ms** (1480x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 138 ms | 372 ms | `ccache`: 137 ms · `sccache`: 159 ms | **175 ms** (2.1x) | **4.1 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 106 ms | 243 ms | `sccache`: 213 ms | **74 ms** (3.3x) | **4.4 ms** (55x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5195 ms | 5043 ms | 5195 ms | Gradle `--build-cache`: 4576 ms | — | **3.8 ms** (1382x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 122 ms | 367 ms | `ccache`: 125 ms · `sccache`: 135 ms | **113 ms** (3.2x) | **1.2 ms** (309x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 159 ms | 60 ms | 162 ms | `sccache`: 157 ms | **43 ms** (3.7x) | **1.9 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3794 ms | 3494 ms | 3794 ms | Gradle `--build-cache`: 3508 ms | — | **1.3 ms** (2853x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 351 ms | 128 ms | 352 ms | `ccache`: 126 ms · `sccache`: 134 ms | **114 ms** (3.1x) | **1.2 ms** (303x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 209 ms | 95 ms | 211 ms | `sccache`: 181 ms | **44 ms** (4.8x) | **1.6 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4573 ms | 4433 ms | 4573 ms | Gradle `--build-cache`: 4332 ms | — | **1.1 ms** (4047x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 737 ms | 159 ms | 726 ms | `ccache`: 317 ms · `sccache`: 265 ms | **252 ms** (2.9x) | **2.3 ms** (321x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 440 ms | 206 ms | 443 ms | `sccache`: 412 ms | **169 ms** (2.6x) | **3.1 ms** (142x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6073 ms | 4540 ms | 6073 ms | Gradle `--build-cache`: 3891 ms | — | **4.4 ms** (1387x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1613 ms | 233 ms | 1759 ms | `ccache`: 363 ms · `sccache`: 924 ms | **413 ms** (4.3x) | **6.3 ms** (279x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 440 ms | 184 ms | 494 ms | `sccache`: 504 ms | **383 ms** (1.29x) | **6.3 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6177 ms | 5862 ms | 6177 ms | Gradle `--build-cache`: 5570 ms | — | **11.2 ms** (552x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **167**.
