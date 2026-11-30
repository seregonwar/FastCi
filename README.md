# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`276028f`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,579** (26x) | **22,409** (18x) | **1,315** (1.9x) MB/s | 501 MB/s | 83.0 -> **0.8 us** (98x) | 76.6 -> **5.1 ms** (**15x**) | 1x | 21.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,374** (24x) | **7,414** (7.6x) | **734** (1.20x) MB/s | 298 MB/s | 158.1 -> **1.8 us** (90x) | 160.4 -> **12.9 ms** (**12x**) | 1x | 50.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,551** (21x) | **61,718** (17x) | **1,482** (2.0x) MB/s | 2,629 MB/s | 28.5 -> **0.4 us** (70x) | 16.6 -> **1.2 ms** (**14x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,319** (49x) | **12,733** (4.1x) | **877** (1.24x) MB/s | 2,302 MB/s | 45.2 -> **0.7 us** (66x) | 20.7 -> **1.8 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,467** (24x) | **16,644** (6.2x) | **1,267** (1.8x) MB/s | 1,397 MB/s | 43.6 -> **0.9 us** (46x) | 28.0 -> **4.3 ms** (**6.5x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,168** (21x) | **67,454** (16x) | **1,482** (3.1x) MB/s | 843 MB/s | 47.8 -> **2.9 us** (16x) | 396.8 -> **22.2 ms** (**18x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): CRC32C HW/C ratio shifted 29.8x -> 20.9x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,168 MB/s**, SSE2 `find_byte` **67,454 MB/s**, statcache **47.8 -> 2.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **396.8 ms** to **22.2 ms** (**17.9x faster**, saving **749.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 647 ms | 104 ms | 357 ms | `ccache`: 105 ms | **115 ms** (3.1x) | **1.6 ms** (223x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 148 ms | 51 ms | 141 ms | `sccache`: n/a | **62 ms** (2.3x) | **3.1 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3859 ms | 3911 ms | 3859 ms | Gradle `--build-cache`: 3727 ms | — | **2.0 ms** (1949x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 397 ms | 143 ms | 372 ms | `ccache`: 141 ms | **164 ms** (2.3x) | **3.7 ms** (100x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 222 ms | 235 ms | `sccache`: n/a | **202 ms** (1.17x) | **4.9 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4974 ms | 4915 ms | 4974 ms | Gradle `--build-cache`: 4366 ms | — | **4.0 ms** (1256x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 347 ms | 105 ms | 342 ms | `ccache`: 102 ms | **91 ms** (3.8x) | **0.6 ms** (589x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 50 ms | 136 ms | `sccache`: 121 ms | **48 ms** (2.8x) | **1.5 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3804 ms | 3646 ms | 3804 ms | Gradle `--build-cache`: 3395 ms | — | **0.7 ms** (5357x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 380 ms | 142 ms | 382 ms | `ccache`: 142 ms | **131 ms** (2.9x) | **0.9 ms** (439x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 106 ms | 238 ms | `sccache`: 212 ms | **54 ms** (4.4x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5093 ms | 5073 ms | 5093 ms | Gradle `--build-cache`: 4714 ms | — | **1.1 ms** (4588x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 812 ms | 168 ms | 613 ms | `ccache`: 297 ms | **210 ms** (2.9x) | **1.3 ms** (468x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 524 ms | 165 ms | 395 ms | `sccache`: 439 ms | **201 ms** (2.0x) | **2.2 ms** (181x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5076 ms | 4050 ms | 5076 ms | Gradle `--build-cache`: 3929 ms | — | **3.0 ms** (1703x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1220 ms | 200 ms | 1236 ms | `ccache`: 373 ms | **251 ms** (4.9x) | **3.6 ms** (339x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 337 ms | 182 ms | 339 ms | `sccache`: n/a | **126 ms** (2.7x) | **3.9 ms** (88x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4455 ms | 4372 ms | 4455 ms | Gradle `--build-cache`: 4117 ms | — | **6.1 ms** (727x) |

Total archived runs in [`history.json`](history.json): **9**.
