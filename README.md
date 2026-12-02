# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`41e3b00`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,471** (26x) | **22,930** (19x) | **1,301** (1.8x) MB/s | 487 MB/s | 88.4 -> **10.5 us** (8.5x) | 90.2 -> **6.6 ms** (**14x**) | 1x | 21.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,071** (24x) | **7,820** (7.9x) | **738** (1.21x) MB/s | 295 MB/s | 180.9 -> **15.4 us** (12x) | 168.4 -> **11.6 ms** (**15x**) | 1x | 47.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,524** (21x) | **64,184** (17x) | **1,477** (2.0x) MB/s | 2,801 MB/s | 33.1 -> **4.3 us** (7.7x) | 19.0 -> **1.4 ms** (**13x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,878** (48x) | **12,681** (4.1x) | **873** (1.23x) MB/s | 2,280 MB/s | 49.9 -> **5.9 us** (8.4x) | 26.3 -> **1.9 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **8,081** (24x) | **12,698** (4.2x) | **1,314** (1.6x) MB/s | 1,541 MB/s | 60.1 -> **12.9 us** (4.7x) | 23.3 -> **4.5 ms** (**5.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,973** (21x) | **36,900** (13x) | **1,218** (2.1x) MB/s | 486 MB/s | 124.2 -> **50.9 us** (2.4x) | 390.9 -> **37.5 ms** (**10x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.7ms -> 37.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,973 MB/s**, SSE2 `find_byte` **36,900 MB/s**, statcache **124.2 -> 50.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **390.9 ms** to **37.5 ms** (**10.4x faster**, saving **706.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 637 ms | 106 ms | 357 ms | `ccache`: 106 ms | **235 ms** (1.5x) | **2.2 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 154 ms | 55 ms | 151 ms | `sccache`: n/a | **91 ms** (1.7x) | **3.4 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4215 ms | 4060 ms | 4215 ms | Gradle `--build-cache`: 3858 ms | — | **2.1 ms** (2027x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 385 ms | 142 ms | 1250 ms | `ccache`: 140 ms | **314 ms** (4.0x) | **4.1 ms** (305x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 243 ms | 108 ms | 235 ms | `sccache`: n/a | **116 ms** (2.0x) | **5.3 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5084 ms | 5077 ms | 5084 ms | Gradle `--build-cache`: 4687 ms | — | **4.4 ms** (1161x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 106 ms | 352 ms | `ccache`: 107 ms | **113 ms** (3.1x) | **0.8 ms** (452x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 145 ms | 51 ms | 140 ms | `sccache`: 121 ms | **69 ms** (2.0x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3927 ms | 3981 ms | 3927 ms | Gradle `--build-cache`: 3555 ms | — | **0.8 ms** (4620x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 382 ms | 138 ms | 371 ms | `ccache`: 133 ms | **143 ms** (2.6x) | **1.1 ms** (326x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 99 ms | 224 ms | `sccache`: 213 ms | **117 ms** (1.9x) | **1.8 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5056 ms | 5046 ms | 5056 ms | Gradle `--build-cache`: 4407 ms | — | **1.2 ms** (4078x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 552 ms | 125 ms | 535 ms | `ccache`: 247 ms | **228 ms** (2.3x) | **1.8 ms** (294x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 317 ms | 126 ms | 331 ms | `sccache`: 361 ms | **256 ms** (1.29x) | **3.0 ms** (108x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3456 ms | 3084 ms | 3456 ms | Gradle `--build-cache`: 2773 ms | — | **7.5 ms** (460x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2257 ms | 298 ms | 2286 ms | `ccache`: 417 ms | **2351 ms** (0.97x) | **10.7 ms** (214x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 494 ms | 226 ms | 500 ms | `sccache`: n/a | **312 ms** (1.6x) | **9.2 ms** (54x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8224 ms | 7910 ms | 8224 ms | Gradle `--build-cache`: 7506 ms | — | **16.4 ms** (502x) |

Total archived runs in [`history.json`](history.json): **74**.
