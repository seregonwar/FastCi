# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1e2653e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,362** (26x) | **22,447** (18x) | **1,295** (1.8x) MB/s | 478 MB/s | 93.5 -> **12.7 us** (7.4x) | 88.4 -> **6.6 ms** (**13x**) | 1x | 22.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,254** (24x) | **8,058** (8.2x) | **736** (1.24x) MB/s | 296 MB/s | 176.0 -> **15.4 us** (11x) | 144.8 -> **12.4 ms** (**12x**) | 1x | 57.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,551** (21x) | **64,190** (17x) | **1,486** (2.0x) MB/s | 2,841 MB/s | 32.1 -> **4.1 us** (7.8x) | 16.8 -> **1.3 ms** (**12x**) | 1x | 14.2 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,453** (47x) | **12,589** (4.2x) | **875** (1.24x) MB/s | 2,405 MB/s | 49.6 -> **5.9 us** (8.5x) | 104.5 -> **2.0 ms** (**52x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,807** (20x) | **17,217** (6.5x) | **1,343** (1.9x) MB/s | 1,442 MB/s | 50.6 -> **11.9 us** (4.2x) | 20.9 -> **4.1 ms** (**5.1x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,096** (21x) | **45,164** (26x) | **1,470** (2.0x) MB/s | 581 MB/s | 87.7 -> **33.0 us** (2.7x) | 420.8 -> **40.2 ms** (**10x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.8ms -> 40.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,096 MB/s**, SSE2 `find_byte` **45,164 MB/s**, statcache **87.7 -> 33.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **420.8 ms** to **40.2 ms** (**10.5x faster**, saving **761.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 551 ms | 111 ms | 359 ms | `ccache`: 110 ms · `sccache`: 121 ms | **237 ms** (1.5x) | **2.6 ms** (140x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 156 ms | 57 ms | 156 ms | `sccache`: 131 ms | **102 ms** (1.5x) | **3.5 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4034 ms | 3887 ms | 4034 ms | Gradle `--build-cache`: 3823 ms | — | **2.6 ms** (1546x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 370 ms | 140 ms | 372 ms | `ccache`: 138 ms · `sccache`: 152 ms | **294 ms** (1.27x) | **4.6 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 105 ms | 235 ms | `sccache`: 209 ms | **124 ms** (1.9x) | **5.4 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5009 ms | 4840 ms | 5009 ms | Gradle `--build-cache`: 4356 ms | — | **3.9 ms** (1301x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 353 ms | 100 ms | 343 ms | `ccache`: 102 ms · `sccache`: 115 ms | **109 ms** (3.1x) | **0.8 ms** (451x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 51 ms | 143 ms | `sccache`: 120 ms | **69 ms** (2.1x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4003 ms | 3573 ms | 4003 ms | Gradle `--build-cache`: 3672 ms | — | **0.8 ms** (5132x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 756 ms | 174 ms | 366 ms | `ccache`: 127 ms · `sccache`: 151 ms | **136 ms** (2.7x) | **1.1 ms** (318x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 102 ms | 224 ms | `sccache`: 200 ms | **92 ms** (2.4x) | **1.7 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4859 ms | 4703 ms | 4859 ms | Gradle `--build-cache`: 4374 ms | — | **1.2 ms** (4049x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 348 ms | 128 ms | 365 ms | `ccache`: 228 ms · `sccache`: 188 ms | **225 ms** (1.6x) | **15.2 ms** (24x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 366 ms | 158 ms | 432 ms | `sccache`: 378 ms | **337 ms** (1.28x) | **2.4 ms** (179x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3320 ms | 3491 ms | 3320 ms | Gradle `--build-cache`: 3613 ms | — | **4.6 ms** (728x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1661 ms | 236 ms | 1676 ms | `ccache`: 334 ms · `sccache`: 1300 ms | **374 ms** (4.5x) | **7.5 ms** (224x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 884 ms | 426 ms | 436 ms | `sccache`: 646 ms | **278 ms** (1.6x) | **6.7 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6367 ms | 6239 ms | 6367 ms | Gradle `--build-cache`: 5928 ms | — | **11.3 ms** (562x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **110**.
