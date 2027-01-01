# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`be74dc9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,360** (26x) | **21,877** (18x) | **1,298** (1.8x) MB/s | 472 MB/s | 70.8 -> **8.2 us** (8.6x) | 61.5 -> **5.4 ms** (**11x**) | 1x | 20.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,337** (24x) | **7,636** (7.8x) | **738** (1.23x) MB/s | 321 MB/s | 100.3 -> **18.1 us** (5.5x) | 148.7 -> **15.7 ms** (**9.4x**) | 1x | 64.0 MiB |
| **Linux x64 (GCC)** | ASM | **8,981** (21x) | **46,457** (13x) | **1,521** (2.1x) MB/s | 2,337 MB/s | 40.9 -> **8.9 us** (4.6x) | 16.2 -> **2.2 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,548** (47x) | **12,668** (4.3x) | **876** (1.24x) MB/s | 2,317 MB/s | 52.3 -> **8.1 us** (6.5x) | 16.6 -> **2.1 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,046** (21x) | **16,064** (6.0x) | **1,207** (1.6x) MB/s | 883 MB/s | 59.6 -> **14.8 us** (4.0x) | 39.2 -> **6.7 ms** (**5.8x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,924** (21x) | **26,426** (9.6x) | **1,225** (2.1x) MB/s | 471 MB/s | 107.0 -> **33.8 us** (3.2x) | 469.8 -> **44.0 ms** (**11x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.8ms -> 6.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,924 MB/s**, SSE2 `find_byte` **26,426 MB/s**, statcache **107.0 -> 33.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **469.8 ms** to **44.0 ms** (**10.7x faster**, saving **851.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 484 ms | 105 ms | 357 ms | `ccache`: 106 ms · `sccache`: 118 ms | **115 ms** (3.1x) | **2.9 ms** (122x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 151 ms | 54 ms | 155 ms | `sccache`: 132 ms | **55 ms** (2.8x) | **4.8 ms** (32x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3977 ms | 4017 ms | 3977 ms | Gradle `--build-cache`: 3937 ms | — | **2.9 ms** (1381x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 588 ms | 145 ms | 390 ms | `ccache`: 138 ms · `sccache`: 158 ms | **162 ms** (2.4x) | **5.1 ms** (76x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 109 ms | 246 ms | `sccache`: 222 ms | **83 ms** (3.0x) | **5.8 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5354 ms | 5170 ms | 5354 ms | Gradle `--build-cache`: 4919 ms | — | **4.7 ms** (1151x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 481 ms | 142 ms | 437 ms | `ccache`: 144 ms · `sccache`: 157 ms | **118 ms** (3.7x) | **1.3 ms** (326x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 66 ms | 175 ms | `sccache`: 161 ms | **47 ms** (3.7x) | **2.1 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4358 ms | 4213 ms | 4358 ms | Gradle `--build-cache`: 3857 ms | — | **1.5 ms** (2905x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 379 ms | 136 ms | 378 ms | `ccache`: 135 ms · `sccache`: 154 ms | **111 ms** (3.4x) | **1.2 ms** (312x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 105 ms | 236 ms | `sccache`: 210 ms | **50 ms** (4.7x) | **1.8 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5186 ms | 5117 ms | 5186 ms | Gradle `--build-cache`: 4661 ms | — | **1.2 ms** (4182x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 834 ms | 152 ms | 694 ms | `ccache`: 331 ms · `sccache`: 280 ms | **174 ms** (4.0x) | **3.0 ms** (234x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 425 ms | 158 ms | 404 ms | `sccache`: 391 ms | **214 ms** (1.9x) | **3.9 ms** (105x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5424 ms | 5241 ms | 5424 ms | Gradle `--build-cache`: 4892 ms | — | **3.6 ms** (1524x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2126 ms | 269 ms | 2143 ms | `ccache`: 368 ms · `sccache`: 1014 ms | **304 ms** (7.0x) | **5.6 ms** (381x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 504 ms | 226 ms | 495 ms | `sccache`: 655 ms | **206 ms** (2.4x) | **5.2 ms** (95x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8415 ms | 8251 ms | 8415 ms | Gradle `--build-cache`: 7820 ms | — | **7.5 ms** (1116x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **218**.
