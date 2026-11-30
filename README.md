# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`d1f438b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,551** (26x) | **23,422** (19x) | 695 MB/s | 488 MB/s | 169.9 -> **0.8 us** (205x) | 63.3 -> **5.0 ms** (**13x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,401** (24x) | **8,117** (8.0x) | 364 MB/s | 286 MB/s | 281.3 -> **1.4 us** (200x) | 154.7 -> **10.4 ms** (**15x**) | 1x | 44.3 MiB |
| **Linux x64 (GCC)** | ASM | **8,819** (20x) | **46,719** (13x) | 592 MB/s | 2,208 MB/s | 76.6 -> **1.2 us** (65x) | 21.9 -> **2.0 ms** (**11x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,930** (46x) | **12,624** (4.0x) | 367 MB/s | 2,061 MB/s | 103.7 -> **0.7 us** (153x) | 35.1 -> **2.1 ms** (**17x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **8,108** (24x) | **17,910** (5.9x) | 375 MB/s | 1,618 MB/s | 105.0 -> **0.9 us** (119x) | 21.8 -> **4.2 ms** (**5.2x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,115** (21x) | **57,197** (19x) | 407 MB/s | 713 MB/s | 118.8 -> **3.0 us** (40x) | 387.7 -> **23.5 ms** (**16x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,115 MB/s**, SSE2 `find_byte` **57,197 MB/s**, statcache **118.8 -> 3.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **387.7 ms** to **23.5 ms** (**16.5x faster**, saving **728.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 527 ms | 94 ms | 346 ms | `ccache`: 99 ms | **103 ms** (3.4x) | **1.6 ms** (209x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 47 ms | 132 ms | `sccache`: n/a | **60 ms** (2.2x) | **3.8 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3936 ms | 3409 ms | 3936 ms | Gradle `--build-cache`: 3634 ms | — | **2.1 ms** (1874x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 435 ms | 141 ms | 380 ms | `ccache`: 138 ms | **163 ms** (2.3x) | **3.4 ms** (113x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 101 ms | 233 ms | `sccache`: n/a | **75 ms** (3.1x) | **5.2 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4971 ms | 4899 ms | 4971 ms | Gradle `--build-cache`: 4558 ms | — | **3.9 ms** (1268x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 459 ms | 152 ms | 458 ms | `ccache`: 153 ms | **141 ms** (3.2x) | **0.9 ms** (487x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 185 ms | 70 ms | 190 ms | `sccache`: 186 ms | **58 ms** (3.3x) | **2.4 ms** (80x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4716 ms | 4673 ms | 4716 ms | Gradle `--build-cache`: 4361 ms | — | **1.3 ms** (3546x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 382 ms | 141 ms | 404 ms | `ccache`: 142 ms | **129 ms** (3.1x) | **1.0 ms** (396x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 107 ms | 237 ms | `sccache`: 211 ms | **56 ms** (4.2x) | **2.4 ms** (101x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5172 ms | 5043 ms | 5172 ms | Gradle `--build-cache`: 4720 ms | — | **1.3 ms** (4104x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 528 ms | 124 ms | 555 ms | `ccache`: 244 ms | **158 ms** (3.5x) | **1.1 ms** (524x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 364 ms | 142 ms | 379 ms | `sccache`: 433 ms | **156 ms** (2.4x) | **3.4 ms** (112x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3177 ms | 3423 ms | 3177 ms | Gradle `--build-cache`: 2735 ms | — | **2.0 ms** (1588x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1437 ms | 246 ms | 1451 ms | `ccache`: 314 ms | **294 ms** (4.9x) | **5.6 ms** (261x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 431 ms | 194 ms | 426 ms | `sccache`: n/a | **225 ms** (1.9x) | **6.1 ms** (70x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5780 ms | 5650 ms | 5780 ms | Gradle `--build-cache`: 5285 ms | — | **9.0 ms** (644x) |

Total archived runs in [`history.json`](history.json): **3**.
