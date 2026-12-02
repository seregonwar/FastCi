# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`771f353`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,442** (26x) | **22,933** (19x) | **1,297** (1.8x) MB/s | 475 MB/s | 90.3 -> **0.9 us** (98x) | 72.0 -> **5.1 ms** (**14x**) | 1x | 20.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,274** (24x) | **8,074** (8.2x) | **736** (1.23x) MB/s | 312 MB/s | 153.3 -> **1.5 us** (102x) | 164.1 -> **10.8 ms** (**15x**) | 1x | 46.2 MiB |
| **Linux x64 (GCC)** | ASM | **8,969** (21x) | **44,945** (13x) | **1,527** (2.1x) MB/s | 2,248 MB/s | 33.2 -> **1.2 us** (28x) | 19.3 -> **2.3 ms** (**8.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,615** (47x) | **12,026** (4.1x) | **877** (1.24x) MB/s | 2,473 MB/s | 44.3 -> **0.7 us** (66x) | 21.4 -> **1.9 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,696** (25x) | **15,979** (6.2x) | **783** (1.24x) MB/s | 729 MB/s | 109.3 -> **2.6 us** (42x) | 68.3 -> **5.1 ms** (**13x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,939** (21x) | **34,139** (12x) | **1,223** (2.1x) MB/s | 489 MB/s | 102.5 -> **24.7 us** (4.2x) | 431.4 -> **36.6 ms** (**12x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,939 MB/s**, SSE2 `find_byte` **34,139 MB/s**, statcache **102.5 -> 24.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **431.4 ms** to **36.6 ms** (**11.8x faster**, saving **789.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 724 ms | 103 ms | 351 ms | `ccache`: 131 ms | **230 ms** (1.5x) | **2.1 ms** (165x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 147 ms | 52 ms | 144 ms | `sccache`: n/a | **63 ms** (2.3x) | **3.3 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3726 ms | 3990 ms | 3726 ms | Gradle `--build-cache`: 3417 ms | — | **2.2 ms** (1663x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 415 ms | 139 ms | 362 ms | `ccache`: 135 ms | **565 ms** (0.64x) | **3.6 ms** (99x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 222 ms | 103 ms | 228 ms | `sccache`: n/a | **75 ms** (3.1x) | **4.4 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4932 ms | 4734 ms | 4932 ms | Gradle `--build-cache`: 4524 ms | — | **3.6 ms** (1359x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 440 ms | 145 ms | 438 ms | `ccache`: 147 ms | **163 ms** (2.7x) | **1.0 ms** (452x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 173 ms | 67 ms | 181 ms | `sccache`: 167 ms | **55 ms** (3.3x) | **2.1 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4454 ms | 4323 ms | 4454 ms | Gradle `--build-cache`: 3858 ms | — | **1.3 ms** (3324x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 363 ms | 138 ms | 384 ms | `ccache`: 139 ms | **140 ms** (2.7x) | **0.9 ms** (409x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 233 ms | 103 ms | 226 ms | `sccache`: 195 ms | **54 ms** (4.2x) | **1.8 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5138 ms | 4972 ms | 5138 ms | Gradle `--build-cache`: 4817 ms | — | **1.1 ms** (4587x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 883 ms | 267 ms | 909 ms | `ccache`: 404 ms | **440 ms** (2.1x) | **2.4 ms** (385x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 918 ms | 302 ms | 693 ms | `sccache`: 665 ms | **265 ms** (2.6x) | **11.1 ms** (63x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6288 ms | 4063 ms | 6288 ms | Gradle `--build-cache`: 5109 ms | — | **60.7 ms** (104x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2288 ms | 314 ms | 2281 ms | `ccache`: 448 ms | **2417 ms** (0.94x) | **9.1 ms** (251x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 506 ms | 234 ms | 507 ms | `sccache`: n/a | **218 ms** (2.3x) | **8.8 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8219 ms | 8044 ms | 8219 ms | Gradle `--build-cache`: 7223 ms | — | **15.5 ms** (529x) |

Total archived runs in [`history.json`](history.json): **55**.
