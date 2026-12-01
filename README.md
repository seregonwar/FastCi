# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`85a4d99`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,858** (21x) | **16,109** (16x) | **1,048** (1.8x) MB/s | 333 MB/s | 159.5 -> **2.1 us** (77x) | 112.0 -> **9.2 ms** (**12x**) | 1x | 25.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,593** (25x) | **8,001** (8.1x) | **742** (1.20x) MB/s | 329 MB/s | 166.4 -> **1.6 us** (106x) | 143.8 -> **10.4 ms** (**14x**) | 1x | 47.2 MiB |
| **Linux x64 (GCC)** | ASM | **9,493** (21x) | **59,806** (16x) | **1,483** (2.0x) MB/s | 2,810 MB/s | 29.1 -> **0.4 us** (71x) | 16.7 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,923** (46x) | **12,622** (4.3x) | **876** (1.23x) MB/s | 2,363 MB/s | 44.9 -> **0.7 us** (67x) | 105.2 -> **2.2 ms** (**48x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,822** (30x) | **14,616** (6.1x) | **1,141** (1.9x) MB/s | 264 MB/s | 267.3 -> **3.0 us** (90x) | 94.8 -> **5.5 ms** (**17x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,588** (21x) | **57,887** (14x) | **1,434** (3.1x) MB/s | 802 MB/s | 49.4 -> **2.7 us** (18x) | 408.0 -> **25.0 ms** (**16x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.5ms -> 9.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,588 MB/s**, SSE2 `find_byte` **57,887 MB/s**, statcache **49.4 -> 2.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **408.0 ms** to **25.0 ms** (**16.3x faster**, saving **766.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 754 ms | 165 ms | 564 ms | `ccache`: 166 ms | **356 ms** (1.6x) | **3.4 ms** (167x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 207 ms | 77 ms | 203 ms | `sccache`: n/a | **81 ms** (2.5x) | **4.9 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5883 ms | 5812 ms | 5883 ms | Gradle `--build-cache`: 5178 ms | — | **3.5 ms** (1700x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 368 ms | 135 ms | 358 ms | `ccache`: 130 ms | **256 ms** (1.40x) | **3.8 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 215 ms | 101 ms | 226 ms | `sccache`: n/a | **74 ms** (3.0x) | **4.6 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4726 ms | 4562 ms | 4726 ms | Gradle `--build-cache`: 4208 ms | — | **3.6 ms** (1309x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 103 ms | 350 ms | `ccache`: 108 ms | **109 ms** (3.2x) | **0.7 ms** (530x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 153 ms | 53 ms | 141 ms | `sccache`: 126 ms | **50 ms** (2.8x) | **1.6 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4202 ms | 3726 ms | 4202 ms | Gradle `--build-cache`: 3649 ms | — | **0.8 ms** (5529x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 1025 ms | 144 ms | 400 ms | `ccache`: 142 ms | **144 ms** (2.8x) | **0.9 ms** (421x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 244 ms | 107 ms | 242 ms | `sccache`: 216 ms | **56 ms** (4.3x) | **2.2 ms** (111x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5273 ms | 5156 ms | 5273 ms | Gradle `--build-cache`: 4752 ms | — | **1.2 ms** (4469x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 925 ms | 210 ms | 986 ms | `ccache`: 399 ms | **368 ms** (2.7x) | **1.7 ms** (573x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 787 ms | 248 ms | 602 ms | `sccache`: 1181 ms | **402 ms** (1.50x) | **11.1 ms** (54x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5560 ms | 5410 ms | 5560 ms | Gradle `--build-cache`: 6317 ms | — | **3.1 ms** (1817x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1325 ms | 200 ms | 1295 ms | `ccache`: 270 ms | **1388 ms** (0.93x) | **4.0 ms** (321x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 379 ms | 167 ms | 376 ms | `sccache`: n/a | **132 ms** (2.9x) | **4.3 ms** (88x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5059 ms | 4864 ms | 5059 ms | Gradle `--build-cache`: 4449 ms | — | **7.3 ms** (693x) |

Total archived runs in [`history.json`](history.json): **34**.
