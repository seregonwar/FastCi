# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`aec8236`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,511** (26x) | **22,450** (18x) | **1,307** (1.9x) MB/s | 511 MB/s | 92.8 -> **0.9 us** (104x) | 77.9 -> **7.3 ms** (**11x**) | 1x | 20.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,443** (25x) | **7,672** (7.6x) | **737** (1.20x) MB/s | 309 MB/s | 156.9 -> **1.2 us** (129x) | 149.1 -> **9.7 ms** (**15x**) | 1x | 50.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,628** (21x) | **64,168** (17x) | **1,481** (2.0x) MB/s | 2,887 MB/s | 28.5 -> **0.4 us** (69x) | 16.9 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,889** (46x) | **12,623** (4.3x) | **871** (1.23x) MB/s | 2,098 MB/s | 44.5 -> **0.7 us** (67x) | 157.1 -> **2.1 ms** (**74x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,479** (34x) | **15,267** (9.3x) | **746** (1.6x) MB/s | 499 MB/s | 47.1 -> **1.1 us** (41x) | 56.0 -> **7.4 ms** (**7.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,081** (21x) | **44,860** (13x) | **1,459** (2.0x) MB/s | 598 MB/s | 53.8 -> **3.5 us** (15x) | 432.6 -> **28.4 ms** (**15x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,081 MB/s**, SSE2 `find_byte` **44,860 MB/s**, statcache **53.8 -> 3.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **432.6 ms** to **28.4 ms** (**15.2x faster**, saving **808.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 727 ms | 109 ms | 353 ms | `ccache`: 107 ms | **117 ms** (3.0x) | **1.8 ms** (195x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 51 ms | 140 ms | `sccache`: n/a | **61 ms** (2.3x) | **3.4 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3984 ms | 4254 ms | 3984 ms | Gradle `--build-cache`: 3588 ms | — | **2.2 ms** (1836x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 375 ms | 138 ms | 367 ms | `ccache`: 134 ms | **154 ms** (2.4x) | **3.5 ms** (106x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 106 ms | 231 ms | `sccache`: n/a | **75 ms** (3.1x) | **4.3 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5014 ms | 4797 ms | 5014 ms | Gradle `--build-cache`: 4438 ms | — | **3.9 ms** (1289x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 345 ms | 97 ms | 341 ms | `ccache`: 101 ms | **93 ms** (3.7x) | **0.7 ms** (517x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 49 ms | 137 ms | `sccache`: 114 ms | **49 ms** (2.8x) | **1.6 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4205 ms | 3946 ms | 4205 ms | Gradle `--build-cache`: 3741 ms | — | **0.7 ms** (5922x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 474 ms | 151 ms | 410 ms | `ccache`: 223 ms | **191 ms** (2.2x) | **1.1 ms** (363x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 252 ms | 111 ms | 247 ms | `sccache`: 216 ms | **124 ms** (2.0x) | **1.9 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5456 ms | 5692 ms | 5456 ms | Gradle `--build-cache`: 5234 ms | — | **1.2 ms** (4509x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1098 ms | 265 ms | 1117 ms | `ccache`: 499 ms | **395 ms** (2.8x) | **1.7 ms** (646x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 982 ms | 295 ms | 551 ms | `sccache`: 873 ms | **289 ms** (1.9x) | **9.2 ms** (60x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6369 ms | 6315 ms | 6369 ms | Gradle `--build-cache`: 4507 ms | — | **2.5 ms** (2548x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1710 ms | 235 ms | 1673 ms | `ccache`: 526 ms | **1708 ms** (0.98x) | **5.5 ms** (305x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 564 ms | 188 ms | 428 ms | `sccache`: n/a | **152 ms** (2.8x) | **5.8 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6166 ms | 5926 ms | 6166 ms | Gradle `--build-cache`: 5525 ms | — | **9.7 ms** (636x) |

Total archived runs in [`history.json`](history.json): **24**.
