# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ae94edb`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,507** (21x) | **19,272** (17x) | **1,247** (1.9x) MB/s | 414 MB/s | 116.9 -> **2.2 us** (53x) | 106.6 -> **8.7 ms** (**12x**) | 1x | 25.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,479** (24x) | **7,976** (8.4x) | **739** (1.18x) MB/s | 365 MB/s | 165.9 -> **1.3 us** (131x) | 176.0 -> **12.1 ms** (**15x**) | 1x | 56.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,412** (21x) | **63,955** (17x) | **1,477** (2.0x) MB/s | 2,602 MB/s | 29.6 -> **0.4 us** (71x) | 16.7 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,185** (48x) | **12,726** (4.3x) | **878** (1.24x) MB/s | 2,361 MB/s | 44.4 -> **0.7 us** (67x) | 24.3 -> **1.9 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,708** (25x) | **15,544** (6.1x) | **1,059** (1.7x) MB/s | 776 MB/s | 57.7 -> **1.0 us** (56x) | 39.6 -> **7.7 ms** (**5.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,105** (21x) | **32,172** (11x) | **1,226** (2.1x) MB/s | 475 MB/s | 76.0 -> **4.3 us** (18x) | 402.8 -> **37.5 ms** (**11x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.0ms -> 8.7ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.9ms -> 7.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,105 MB/s**, SSE2 `find_byte` **32,172 MB/s**, statcache **76.0 -> 4.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **402.8 ms** to **37.5 ms** (**10.7x faster**, saving **730.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 531 ms | 169 ms | 507 ms | `ccache`: 259 ms | **361 ms** (1.40x) | **3.0 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 220 ms | 81 ms | 215 ms | `sccache`: n/a | **81 ms** (2.7x) | **4.3 ms** (50x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5776 ms | 5413 ms | 5776 ms | Gradle `--build-cache`: 5005 ms | — | **3.4 ms** (1694x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 1129 ms | 253 ms | 357 ms | `ccache`: 127 ms | **281 ms** (1.27x) | **3.5 ms** (103x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 215 ms | 98 ms | 215 ms | `sccache`: n/a | **75 ms** (2.9x) | **4.6 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4669 ms | 4580 ms | 4669 ms | Gradle `--build-cache`: 4354 ms | — | **3.5 ms** (1326x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 115 ms | 367 ms | `ccache`: 116 ms | **119 ms** (3.1x) | **0.7 ms** (517x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 156 ms | 57 ms | 155 ms | `sccache`: 143 ms | **52 ms** (3.0x) | **1.7 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4381 ms | 4262 ms | 4381 ms | Gradle `--build-cache`: 3976 ms | — | **0.8 ms** (5409x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 138 ms | 372 ms | `ccache`: 133 ms | **141 ms** (2.6x) | **1.0 ms** (376x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 103 ms | 233 ms | `sccache`: 214 ms | **56 ms** (4.2x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5226 ms | 5125 ms | 5226 ms | Gradle `--build-cache`: 4915 ms | — | **1.1 ms** (4584x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 831 ms | 180 ms | 807 ms | `ccache`: 362 ms | **360 ms** (2.2x) | **2.4 ms** (334x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 581 ms | 198 ms | 514 ms | `sccache`: 527 ms | **202 ms** (2.5x) | **3.6 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6364 ms | 5779 ms | 6364 ms | Gradle `--build-cache`: 5351 ms | — | **4.2 ms** (1508x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2303 ms | 350 ms | 2340 ms | `ccache`: 448 ms | **2356 ms** (0.99x) | **7.7 ms** (303x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 502 ms | 231 ms | 505 ms | `sccache`: n/a | **200 ms** (2.5x) | **8.5 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8160 ms | 7918 ms | 8160 ms | Gradle `--build-cache`: 7635 ms | — | **16.0 ms** (510x) |

Total archived runs in [`history.json`](history.json): **50**.
