# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c05a35c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **6,988** (21x) | **15,839** (18x) | **1,025** (1.8x) MB/s | 362 MB/s | 160.4 -> **24.0 us** (6.7x) | 110.0 -> **10.9 ms** (**10x**) | 1x | 26.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,310** (24x) | **7,911** (7.9x) | **735** (1.20x) MB/s | 304 MB/s | 187.1 -> **16.1 us** (12x) | 153.7 -> **13.1 ms** (**12x**) | 1x | 53.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,579** (21x) | **61,577** (17x) | **1,472** (2.0x) MB/s | 2,619 MB/s | 32.7 -> **4.2 us** (7.8x) | 16.1 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,108** (48x) | **12,732** (4.0x) | **877** (1.24x) MB/s | 2,406 MB/s | 49.5 -> **6.1 us** (8.1x) | 19.2 -> **2.0 ms** (**9.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,501** (27x) | **16,304** (6.7x) | **1,203** (2.1x) MB/s | 537 MB/s | 162.7 -> **39.5 us** (4.1x) | 43.3 -> **7.0 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,440** (21x) | **59,761** (15x) | **1,399** (3.1x) MB/s | 674 MB/s | 74.5 -> **23.1 us** (3.2x) | 353.8 -> **25.1 ms** (**14x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.7ms -> 10.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,440 MB/s**, SSE2 `find_byte` **59,761 MB/s**, statcache **74.5 -> 23.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **353.8 ms** to **25.1 ms** (**14.1x faster**, saving **657.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 559 ms | 177 ms | 548 ms | `ccache`: 178 ms | **396 ms** (1.38x) | **3.5 ms** (156x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 213 ms | 80 ms | 211 ms | `sccache`: n/a | **120 ms** (1.8x) | **5.0 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5093 ms | 5177 ms | 5093 ms | Gradle `--build-cache`: 4908 ms | — | **3.6 ms** (1403x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 394 ms | 141 ms | 769 ms | `ccache`: 141 ms | **305 ms** (2.5x) | **4.2 ms** (185x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 236 ms | 107 ms | 238 ms | `sccache`: n/a | **136 ms** (1.7x) | **5.0 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5165 ms | 5094 ms | 5165 ms | Gradle `--build-cache`: 4738 ms | — | **4.1 ms** (1254x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 345 ms | 100 ms | 341 ms | `ccache`: 103 ms | **110 ms** (3.1x) | **0.7 ms** (461x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 143 ms | 50 ms | 139 ms | `sccache`: 121 ms | **67 ms** (2.1x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4125 ms | 3991 ms | 4125 ms | Gradle `--build-cache`: 3632 ms | — | **0.8 ms** (5092x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 361 ms | 139 ms | 352 ms | `ccache`: 136 ms | **137 ms** (2.6x) | **1.1 ms** (323x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 218 ms | 100 ms | 228 ms | `sccache`: 194 ms | **89 ms** (2.6x) | **1.7 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4726 ms | 4680 ms | 4726 ms | Gradle `--build-cache`: 4567 ms | — | **1.2 ms** (3971x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 871 ms | 208 ms | 916 ms | `ccache`: 342 ms | **410 ms** (2.2x) | **2.4 ms** (388x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 619 ms | 252 ms | 605 ms | `sccache`: 663 ms | **580 ms** (1.04x) | **4.6 ms** (131x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 10525 ms | 6730 ms | 10525 ms | Gradle `--build-cache`: 5908 ms | — | **3.1 ms** (3406x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1437 ms | 225 ms | 1437 ms | `ccache`: 316 ms | **1463 ms** (0.98x) | **6.3 ms** (226x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 418 ms | 224 ms | 406 ms | `sccache`: n/a | **261 ms** (1.6x) | **5.4 ms** (75x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5105 ms | 4860 ms | 5105 ms | Gradle `--build-cache`: 4438 ms | — | **8.2 ms** (626x) |

Total archived runs in [`history.json`](history.json): **86**.
