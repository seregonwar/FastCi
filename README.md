# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`69de9f7`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,755** (20x) | **16,165** (16x) | 588 MB/s | 326 MB/s | 151.9 -> **2.1 us** (72x) | 101.1 -> **8.5 ms** (**12x**) | 1x | 20.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,149** (24x) | **8,125** (8.4x) | 628 MB/s | 287 MB/s | 154.6 -> **1.6 us** (97x) | 158.5 -> **10.4 ms** (**15x**) | 1x | 50.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,993** (21x) | **35,709** (19x) | 588 MB/s | 1,773 MB/s | 39.2 -> **1.3 us** (29x) | 29.0 -> **2.5 ms** (**11x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,540** (47x) | **12,620** (4.0x) | 705 MB/s | 2,337 MB/s | 44.8 -> **0.9 us** (50x) | 23.4 -> **1.9 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,181** (27x) | **11,184** (4.1x) | 666 MB/s | 1,292 MB/s | 75.4 -> **1.0 us** (75x) | 62.5 -> **4.8 ms** (**13x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,710** (30x) | **64,274** (16x) | 455 MB/s | 787 MB/s | 49.1 -> **2.9 us** (17x) | 345.6 -> **20.2 ms** (**17x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.0ms -> 8.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,710 MB/s**, SSE2 `find_byte` **64,274 MB/s**, statcache **49.1 -> 2.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **345.6 ms** to **20.2 ms** (**17.1x faster**, saving **650.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 574 ms | 162 ms | 557 ms | `ccache`: 168 ms | **183 ms** (3.0x) | **2.7 ms** (203x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 211 ms | 78 ms | 209 ms | `sccache`: n/a | **80 ms** (2.6x) | **4.3 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5691 ms | 5788 ms | 5691 ms | Gradle `--build-cache`: 5225 ms | — | **3.4 ms** (1689x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 414 ms | 152 ms | 401 ms | `ccache`: 149 ms | **181 ms** (2.2x) | **3.8 ms** (105x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 260 ms | 118 ms | 259 ms | `sccache`: n/a | **81 ms** (3.2x) | **4.5 ms** (57x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5573 ms | 5526 ms | 5573 ms | Gradle `--build-cache`: 5213 ms | — | **4.2 ms** (1314x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 551 ms | 160 ms | 548 ms | `ccache`: 165 ms | **149 ms** (3.7x) | **1.1 ms** (517x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 207 ms | 76 ms | 200 ms | `sccache`: 188 ms | **58 ms** (3.4x) | **2.4 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5645 ms | 5448 ms | 5645 ms | Gradle `--build-cache`: 5114 ms | — | **1.5 ms** (3788x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 140 ms | 687 ms | `ccache`: 136 ms | **128 ms** (5.4x) | **0.9 ms** (755x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 99 ms | 229 ms | `sccache`: 204 ms | **54 ms** (4.2x) | **1.7 ms** (136x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5019 ms | 4913 ms | 5019 ms | Gradle `--build-cache`: 4755 ms | — | **1.1 ms** (4735x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1179 ms | 242 ms | 741 ms | `ccache`: 304 ms | **241 ms** (3.1x) | **2.0 ms** (367x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 545 ms | 184 ms | 517 ms | `sccache`: 528 ms | **163 ms** (3.2x) | **5.8 ms** (90x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4457 ms | 4290 ms | 4457 ms | Gradle `--build-cache`: 3630 ms | — | **2.7 ms** (1645x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1270 ms | 197 ms | 1309 ms | `ccache`: 280 ms | **209 ms** (6.3x) | **3.9 ms** (340x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 348 ms | 158 ms | 333 ms | `sccache`: n/a | **125 ms** (2.7x) | **4.0 ms** (83x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4630 ms | 4666 ms | 4630 ms | Gradle `--build-cache`: 4466 ms | — | **6.5 ms** (707x) |

Total archived runs in [`history.json`](history.json): **8**.
