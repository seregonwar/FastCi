# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e9995ff`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,448** (26x) | **22,614** (19x) | **1,293** (1.8x) MB/s | 467 MB/s | 90.4 -> **0.9 us** (96x) | 68.2 -> **6.5 ms** (**10x**) | 1x | 23.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,374** (24x) | **7,935** (8.2x) | **737** (1.24x) MB/s | 293 MB/s | 161.1 -> **1.6 us** (102x) | 164.6 -> **14.1 ms** (**12x**) | 1x | 58.3 MiB |
| **Linux x64 (GCC)** | ASM | **8,915** (20x) | **45,462** (13x) | **1,533** (2.1x) MB/s | 2,249 MB/s | 33.5 -> **1.2 us** (28x) | 44.3 -> **2.2 ms** (**20x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,316** (47x) | **12,561** (4.3x) | **875** (1.23x) MB/s | 2,184 MB/s | 45.0 -> **0.7 us** (67x) | 35.8 -> **2.1 ms** (**17x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,571** (24x) | **16,349** (5.6x) | **1,202** (1.6x) MB/s | 937 MB/s | 49.1 -> **1.0 us** (51x) | 46.7 -> **8.0 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,811** (21x) | **57,943** (14x) | **1,463** (3.1x) MB/s | 788 MB/s | 49.3 -> **2.6 us** (19x) | 407.5 -> **27.3 ms** (**15x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.3ms -> 8.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,811 MB/s**, SSE2 `find_byte` **57,943 MB/s**, statcache **49.3 -> 2.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **407.5 ms** to **27.3 ms** (**14.9x faster**, saving **760.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 649 ms | 105 ms | 350 ms | `ccache`: 102 ms | **213 ms** (1.6x) | **1.8 ms** (199x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 143 ms | 50 ms | 137 ms | `sccache`: n/a | **61 ms** (2.2x) | **3.2 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3888 ms | 3973 ms | 3888 ms | Gradle `--build-cache`: 3668 ms | — | **1.8 ms** (2196x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 768 ms | 150 ms | 395 ms | `ccache`: 146 ms | **275 ms** (1.44x) | **3.7 ms** (106x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 253 ms | 110 ms | 252 ms | `sccache`: n/a | **83 ms** (3.0x) | **4.6 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5713 ms | 5512 ms | 5713 ms | Gradle `--build-cache`: 5021 ms | — | **4.0 ms** (1443x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 474 ms | 142 ms | 445 ms | `ccache`: 144 ms | **157 ms** (2.8x) | **1.1 ms** (412x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 175 ms | 66 ms | 176 ms | `sccache`: 173 ms | **56 ms** (3.1x) | **2.0 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4585 ms | 4450 ms | 4585 ms | Gradle `--build-cache`: 4131 ms | — | **1.3 ms** (3473x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 382 ms | 148 ms | 403 ms | `ccache`: 151 ms | **149 ms** (2.7x) | **1.0 ms** (392x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 250 ms | 113 ms | 247 ms | `sccache`: 225 ms | **58 ms** (4.3x) | **2.1 ms** (120x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5617 ms | 5487 ms | 5617 ms | Gradle `--build-cache`: 5173 ms | — | **1.2 ms** (4760x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1048 ms | 274 ms | 1201 ms | `ccache`: 407 ms | **376 ms** (3.2x) | **3.2 ms** (375x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 800 ms | 267 ms | 684 ms | `sccache`: 709 ms | **225 ms** (3.0x) | **5.1 ms** (133x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 11652 ms | 7456 ms | 11652 ms | Gradle `--build-cache`: 5218 ms | — | **3.3 ms** (3574x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1419 ms | 240 ms | 1393 ms | `ccache`: 283 ms | **1422 ms** (0.98x) | **4.2 ms** (333x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 442 ms | 166 ms | 349 ms | `sccache`: n/a | **125 ms** (2.8x) | **4.1 ms** (84x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4707 ms | 4471 ms | 4707 ms | Gradle `--build-cache`: 4231 ms | — | **6.6 ms** (710x) |

Total archived runs in [`history.json`](history.json): **33**.
