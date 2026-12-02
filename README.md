# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6d3ee31`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,516** (26x) | **22,927** (19x) | **1,312** (1.9x) MB/s | 476 MB/s | 90.1 -> **10.5 us** (8.5x) | 72.5 -> **6.6 ms** (**11x**) | 1x | 23.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,398** (24x) | **7,912** (8.0x) | **736** (1.21x) MB/s | 338 MB/s | 168.9 -> **15.2 us** (11x) | 163.8 -> **14.3 ms** (**11x**) | 1x | 55.3 MiB |
| **Linux x64 (GCC)** | ASM | **6,936** (20x) | **35,211** (13x) | **1,195** (2.1x) MB/s | 1,836 MB/s | 53.0 -> **12.4 us** (4.3x) | 20.7 -> **2.9 ms** (**7.2x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,301** (47x) | **12,386** (4.0x) | **876** (1.23x) MB/s | 2,414 MB/s | 50.0 -> **6.5 us** (7.6x) | 24.2 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,536** (22x) | **14,870** (5.3x) | **1,208** (1.6x) MB/s | 1,094 MB/s | 72.0 -> **24.8 us** (2.9x) | 36.6 -> **8.6 ms** (**4.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,035** (21x) | **30,952** (11x) | **1,212** (2.1x) MB/s | 489 MB/s | 125.5 -> **50.9 us** (2.5x) | 471.6 -> **39.4 ms** (**12x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 28.7x -> 22.3x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 27.1ms -> 39.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,035 MB/s**, SSE2 `find_byte` **30,952 MB/s**, statcache **125.5 -> 50.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **471.6 ms** to **39.4 ms** (**12.0x faster**, saving **864.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 515 ms | 107 ms | 351 ms | `ccache`: 107 ms | **235 ms** (1.49x) | **2.4 ms** (144x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 159 ms | 59 ms | 159 ms | `sccache`: n/a | **92 ms** (1.7x) | **3.5 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4163 ms | 3755 ms | 4163 ms | Gradle `--build-cache`: 3734 ms | — | **2.5 ms** (1633x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 378 ms | 139 ms | 375 ms | `ccache`: 136 ms | **281 ms** (1.33x) | **4.0 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 101 ms | 226 ms | `sccache`: n/a | **125 ms** (1.8x) | **4.8 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4853 ms | 4769 ms | 4853 ms | Gradle `--build-cache`: 4475 ms | — | **4.4 ms** (1113x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 562 ms | 181 ms | 561 ms | `ccache`: 178 ms | **205 ms** (2.7x) | **1.5 ms** (371x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 212 ms | 84 ms | 215 ms | `sccache`: 204 ms | **95 ms** (2.3x) | **2.6 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5552 ms | 5196 ms | 5552 ms | Gradle `--build-cache`: 4924 ms | — | **1.9 ms** (2985x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 142 ms | 383 ms | `ccache`: 138 ms | **144 ms** (2.7x) | **1.1 ms** (355x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 220 ms | 101 ms | 222 ms | `sccache`: 199 ms | **81 ms** (2.7x) | **1.7 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4829 ms | 4668 ms | 4829 ms | Gradle `--build-cache`: 4299 ms | — | **1.2 ms** (4024x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 765 ms | 193 ms | 789 ms | `ccache`: 334 ms | **359 ms** (2.2x) | **2.4 ms** (327x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 836 ms | 220 ms | 488 ms | `sccache`: 707 ms | **368 ms** (1.33x) | **2.6 ms** (186x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5419 ms | 5396 ms | 5419 ms | Gradle `--build-cache`: 5030 ms | — | **3.9 ms** (1400x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2260 ms | 299 ms | 2244 ms | `ccache`: 420 ms | **2354 ms** (0.95x) | **10.6 ms** (211x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 507 ms | 231 ms | 514 ms | `sccache`: n/a | **313 ms** (1.6x) | **9.5 ms** (54x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8030 ms | 7831 ms | 8030 ms | Gradle `--build-cache`: 7302 ms | — | **16.7 ms** (480x) |

Total archived runs in [`history.json`](history.json): **65**.
