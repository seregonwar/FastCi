# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e4fba80`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,007** (21x) | **19,952** (18x) | **1,334** (1.8x) MB/s | 447 MB/s | 86.4 -> **15.2 us** (5.7x) | 79.0 -> **6.6 ms** (**12x**) | 1x | 18.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,568** (25x) | **8,044** (8.2x) | **732** (1.20x) MB/s | 296 MB/s | 99.0 -> **16.9 us** (5.9x) | 147.7 -> **13.9 ms** (**11x**) | 1x | 47.6 MiB |
| **Linux x64 (GCC)** | ASM | **8,905** (20x) | **46,590** (13x) | **1,537** (2.1x) MB/s | 2,296 MB/s | 41.4 -> **8.7 us** (4.7x) | 15.3 -> **2.2 ms** (**7.0x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,942** (48x) | **12,630** (4.0x) | **877** (1.25x) MB/s | 2,332 MB/s | 51.6 -> **8.3 us** (6.2x) | 16.4 -> **1.9 ms** (**8.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,417** (26x) | **15,873** (5.9x) | **1,156** (1.6x) MB/s | 589 MB/s | 60.6 -> **14.5 us** (4.2x) | 45.5 -> **7.5 ms** (**6.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,101** (21x) | **45,924** (13x) | **1,464** (2.0x) MB/s | 611 MB/s | 72.1 -> **22.0 us** (3.3x) | 381.6 -> **24.9 ms** (**15x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.2x -> 20.6x
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 38.6x -> 24.7x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 7.4ms -> 13.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,101 MB/s**, SSE2 `find_byte` **45,924 MB/s**, statcache **72.1 -> 22.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **381.6 ms** to **24.9 ms** (**15.3x faster**, saving **713.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 849 ms | 247 ms | 442 ms | `ccache`: 146 ms · `sccache`: 161 ms | **173 ms** (2.6x) | **2.8 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 178 ms | 68 ms | 179 ms | `sccache`: 172 ms | **72 ms** (2.5x) | **3.7 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4419 ms | 4326 ms | 4419 ms | Gradle `--build-cache`: 3934 ms | — | **3.2 ms** (1372x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 390 ms | 143 ms | 385 ms | `ccache`: 138 ms · `sccache`: 154 ms | **174 ms** (2.2x) | **4.1 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 106 ms | 231 ms | `sccache`: 211 ms | **79 ms** (2.9x) | **4.9 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5212 ms | 5097 ms | 5212 ms | Gradle `--build-cache`: 4775 ms | — | **3.8 ms** (1375x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 441 ms | 144 ms | 437 ms | `ccache`: 148 ms · `sccache`: 161 ms | **137 ms** (3.2x) | **1.3 ms** (346x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 180 ms | 259 ms | 181 ms | `sccache`: 174 ms | **48 ms** (3.8x) | **2.0 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4591 ms | 4413 ms | 4591 ms | Gradle `--build-cache`: 4047 ms | — | **1.4 ms** (3256x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 140 ms | 371 ms | `ccache`: 133 ms · `sccache`: 149 ms | **124 ms** (3.0x) | **1.2 ms** (315x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 102 ms | 228 ms | `sccache`: 200 ms | **47 ms** (4.9x) | **1.8 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5034 ms | 5055 ms | 5034 ms | Gradle `--build-cache`: 4857 ms | — | **1.2 ms** (4339x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 781 ms | 202 ms | 1190 ms | `ccache`: 314 ms · `sccache`: 305 ms | **256 ms** (4.6x) | **2.4 ms** (502x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 483 ms | 171 ms | 437 ms | `sccache`: 357 ms | **154 ms** (2.8x) | **2.8 ms** (157x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4362 ms | 4608 ms | 4362 ms | Gradle `--build-cache`: 3478 ms | — | **7.7 ms** (565x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1617 ms | 217 ms | 1592 ms | `ccache`: 296 ms · `sccache`: 740 ms | **248 ms** (6.4x) | **6.3 ms** (251x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 406 ms | 187 ms | 403 ms | `sccache`: 506 ms | **166 ms** (2.4x) | **6.2 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5959 ms | 5850 ms | 5959 ms | Gradle `--build-cache`: 5471 ms | — | **10.6 ms** (564x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **176**.
