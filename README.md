# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`45fd65e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,526** (26x) | **21,840** (18x) | **1,305** (1.8x) MB/s | 491 MB/s | 71.1 -> **9.3 us** (7.7x) | 58.2 -> **3.9 ms** (**15x**) | 1x | 16.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **13,556** (36x) | **12,149** (8.2x) | **935** (1.17x) MB/s | 434 MB/s | 77.9 -> **14.3 us** (5.5x) | 107.7 -> **10.1 ms** (**11x**) | 1x | 68.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,489** (21x) | **59,634** (16x) | **1,480** (2.0x) MB/s | 2,651 MB/s | 33.9 -> **5.0 us** (6.8x) | 11.1 -> **1.4 ms** (**7.8x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,628** (52x) | **16,750** (5.5x) | **1,011** (1.25x) MB/s | 3,060 MB/s | 42.7 -> **6.3 us** (6.8x) | 9.6 -> **1.3 ms** (**7.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,034** (22x) | **16,282** (6.3x) | **1,182** (1.7x) MB/s | 1,179 MB/s | 57.8 -> **12.9 us** (4.5x) | 34.7 -> **4.9 ms** (**7.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,644** (20x) | **26,379** (8.1x) | **1,195** (1.8x) MB/s | 476 MB/s | 96.1 -> **28.9 us** (3.3x) | 383.0 -> **38.7 ms** (**9.9x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 6.5ms -> 10.1ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.8ms -> 38.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,644 MB/s**, SSE2 `find_byte` **26,379 MB/s**, statcache **96.1 -> 28.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **383.0 ms** to **38.7 ms** (**9.9x faster**, saving **688.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 730 ms | 102 ms | 350 ms | `ccache`: 103 ms · `sccache`: 114 ms | **122 ms** (2.9x) | **2.9 ms** (120x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 53 ms | 143 ms | `sccache`: 126 ms | **54 ms** (2.6x) | **4.3 ms** (33x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3876 ms | 3998 ms | 3876 ms | Gradle `--build-cache`: 3714 ms | — | **2.8 ms** (1379x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 89 ms | 257 ms | `ccache`: 85 ms · `sccache`: 96 ms | **112 ms** (2.3x) | **3.2 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 161 ms | 74 ms | 158 ms | `sccache`: 147 ms | **55 ms** (2.9x) | **3.8 ms** (41x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2811 ms | 2703 ms | 2811 ms | Gradle `--build-cache`: 2494 ms | — | **3.9 ms** (717x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 350 ms | 104 ms | 349 ms | `ccache`: 109 ms · `sccache`: 118 ms | **100 ms** (3.5x) | **0.8 ms** (411x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 53 ms | 147 ms | `sccache`: 126 ms | **39 ms** (3.8x) | **1.6 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4212 ms | 4057 ms | 4212 ms | Gradle `--build-cache`: 3482 ms | — | **0.8 ms** (5075x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 255 ms | 85 ms | 253 ms | `ccache`: 85 ms · `sccache`: 96 ms | **78 ms** (3.2x) | **0.8 ms** (305x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 159 ms | 73 ms | 158 ms | `sccache`: 144 ms | **35 ms** (4.5x) | **1.3 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2794 ms | 2683 ms | 2794 ms | Gradle `--build-cache`: 2433 ms | — | **0.8 ms** (3288x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 698 ms | 157 ms | 616 ms | `ccache`: 337 ms · `sccache`: 236 ms | **264 ms** (2.3x) | **2.3 ms** (268x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 430 ms | 166 ms | 452 ms | `sccache`: 415 ms | **167 ms** (2.7x) | **2.5 ms** (179x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4506 ms | 4817 ms | 4506 ms | Gradle `--build-cache`: 3993 ms | — | **3.0 ms** (1507x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2173 ms | 277 ms | 2169 ms | `ccache`: 367 ms · `sccache`: 977 ms | **332 ms** (6.5x) | **11.2 ms** (194x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 513 ms | 233 ms | 531 ms | `sccache`: 658 ms | **224 ms** (2.4x) | **8.5 ms** (63x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7973 ms | 7878 ms | 7973 ms | Gradle `--build-cache`: 7226 ms | — | **13.0 ms** (613x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **211**.
