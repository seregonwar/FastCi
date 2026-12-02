# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b82f281`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **11,160** (21x) | **34,231** (16x) | **1,405** (2.9x) MB/s | 715 MB/s | 110.5 -> **14.3 us** (7.7x) | 80.9 -> **5.9 ms** (**14x**) | 1x | 24.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,242** (24x) | **7,812** (8.2x) | **738** (1.19x) MB/s | 302 MB/s | 181.1 -> **16.0 us** (11x) | 160.8 -> **11.5 ms** (**14x**) | 1x | 49.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,339** (20x) | **64,189** (17x) | **1,450** (2.0x) MB/s | 2,655 MB/s | 34.1 -> **4.1 us** (8.2x) | 16.7 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,538** (47x) | **12,555** (4.0x) | **877** (1.24x) MB/s | 2,254 MB/s | 51.1 -> **6.2 us** (8.3x) | 94.9 -> **2.2 ms** (**43x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,407** (24x) | **16,552** (5.9x) | **1,022** (1.40x) MB/s | 607 MB/s | 141.4 -> **14.7 us** (9.6x) | 41.8 -> **7.2 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,933** (21x) | **35,263** (13x) | **1,223** (2.1x) MB/s | 464 MB/s | 133.3 -> **56.7 us** (2.3x) | 457.4 -> **43.2 ms** (**11x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 31.2ms -> 43.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,933 MB/s**, SSE2 `find_byte` **35,263 MB/s**, statcache **133.3 -> 56.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **457.4 ms** to **43.2 ms** (**10.6x faster**, saving **828.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 549 ms | 120 ms | 343 ms | `ccache`: 120 ms · `sccache`: 133 ms | **355 ms** (0.97x) | **2.4 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 152 ms | 58 ms | 161 ms | `sccache`: 141 ms | **103 ms** (1.6x) | **3.2 ms** (50x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3320 ms | 3406 ms | 3320 ms | Gradle `--build-cache`: 2886 ms | — | **2.5 ms** (1350x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 469 ms | 149 ms | 400 ms | `ccache`: 143 ms · `sccache`: 159 ms | **307 ms** (1.30x) | **4.2 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 253 ms | 115 ms | 249 ms | `sccache`: 221 ms | **143 ms** (1.7x) | **6.2 ms** (40x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5351 ms | 5196 ms | 5351 ms | Gradle `--build-cache`: 4888 ms | — | **4.6 ms** (1171x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 363 ms | 113 ms | 356 ms | `ccache`: 113 ms · `sccache`: 126 ms | **117 ms** (3.0x) | **0.8 ms** (445x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 55 ms | 148 ms | `sccache`: 133 ms | **72 ms** (2.1x) | **1.7 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4289 ms | 4031 ms | 4289 ms | Gradle `--build-cache`: 3886 ms | — | **0.8 ms** (5106x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 387 ms | 144 ms | 395 ms | `ccache`: 146 ms · `sccache`: 161 ms | **152 ms** (2.6x) | **1.2 ms** (335x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 243 ms | 106 ms | 237 ms | `sccache`: 213 ms | **95 ms** (2.5x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5321 ms | 5013 ms | 5321 ms | Gradle `--build-cache`: 4744 ms | — | **1.2 ms** (4362x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 744 ms | 172 ms | 855 ms | `ccache`: 324 ms · `sccache`: 298 ms | **342 ms** (2.5x) | **4.7 ms** (181x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 549 ms | 222 ms | 473 ms | `sccache`: 617 ms | **424 ms** (1.12x) | **2.9 ms** (162x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5245 ms | 4741 ms | 5245 ms | Gradle `--build-cache`: 4660 ms | — | **3.6 ms** (1461x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2307 ms | 324 ms | 2345 ms | `ccache`: 430 ms · `sccache`: 1596 ms | **511 ms** (4.6x) | **11.0 ms** (213x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 542 ms | 253 ms | 523 ms | `sccache`: 776 ms | **342 ms** (1.5x) | **9.8 ms** (53x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8369 ms | 8307 ms | 8369 ms | Gradle `--build-cache`: 7783 ms | — | **17.4 ms** (480x) |

Total archived runs in [`history.json`](history.json): **94**.
