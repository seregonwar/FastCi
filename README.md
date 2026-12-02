# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c66d24c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,899** (21x) | **16,076** (16x) | **1,045** (1.8x) MB/s | 332 MB/s | 168.9 -> **20.9 us** (8.1x) | 105.5 -> **10.9 ms** (**9.7x**) | 1x | 26.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,419** (24x) | **7,795** (7.8x) | **728** (1.23x) MB/s | 320 MB/s | 193.0 -> **15.6 us** (12x) | 147.3 -> **10.3 ms** (**14x**) | 1x | 39.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,497** (21x) | **64,180** (18x) | **1,482** (2.0x) MB/s | 2,652 MB/s | 33.6 -> **4.3 us** (7.7x) | 16.3 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,844** (48x) | **12,716** (4.0x) | **874** (1.24x) MB/s | 2,301 MB/s | 50.0 -> **6.1 us** (8.2x) | 23.0 -> **2.0 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,299** (37x) | **11,132** (9.6x) | **495** (0.93x) MB/s | 147 MB/s | 119.4 -> **51.9 us** (2.3x) | 126.2 -> **16.2 ms** (**7.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,319** (18x) | **66,667** (17x) | **1,519** (1.9x) MB/s | 622 MB/s | 69.5 -> **22.7 us** (3.1x) | 425.8 -> **32.2 ms** (**13x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.6ms -> 16.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,319 MB/s**, SSE2 `find_byte` **66,667 MB/s**, statcache **69.5 -> 22.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **425.8 ms** to **32.2 ms** (**13.2x faster**, saving **787.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 573 ms | 162 ms | 563 ms | `ccache`: 165 ms · `sccache`: 185 ms | **385 ms** (1.46x) | **3.4 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 218 ms | 79 ms | 211 ms | `sccache`: 205 ms | **118 ms** (1.8x) | **4.6 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5843 ms | 5794 ms | 5843 ms | Gradle `--build-cache`: 5200 ms | — | **3.5 ms** (1646x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 369 ms | 137 ms | 368 ms | `ccache`: 132 ms · `sccache`: 148 ms | **274 ms** (1.34x) | **3.9 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 105 ms | 235 ms | `sccache`: 210 ms | **127 ms** (1.9x) | **5.0 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4888 ms | 4726 ms | 4888 ms | Gradle `--build-cache`: 4391 ms | — | **4.1 ms** (1201x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 346 ms | 98 ms | 342 ms | `ccache`: 101 ms · `sccache`: 114 ms | **110 ms** (3.1x) | **0.7 ms** (469x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 146 ms | 51 ms | 140 ms | `sccache`: 123 ms | **70 ms** (2.0x) | **1.7 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4166 ms | 3901 ms | 4166 ms | Gradle `--build-cache`: 3894 ms | — | **0.8 ms** (5207x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 139 ms | 378 ms | `ccache`: 136 ms · `sccache`: 151 ms | **139 ms** (2.7x) | **1.1 ms** (332x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 229 ms | 102 ms | 230 ms | `sccache`: 193 ms | **101 ms** (2.3x) | **1.8 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4998 ms | 4764 ms | 4998 ms | Gradle `--build-cache`: 4449 ms | — | **1.2 ms** (4308x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 4550 ms | 587 ms | 2652 ms | `ccache`: 661 ms · `sccache`: 527 ms | **554 ms** (4.8x) | **7.2 ms** (370x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 892 ms | 269 ms | 752 ms | `sccache`: 904 ms | **436 ms** (1.7x) | **5.4 ms** (139x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 13026 ms | 11523 ms | 13026 ms | Gradle `--build-cache`: 8415 ms | — | **6.5 ms** (2013x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1450 ms | 223 ms | 1521 ms | `ccache`: 318 ms · `sccache`: 1023 ms | **316 ms** (4.8x) | **6.6 ms** (230x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 410 ms | 200 ms | 461 ms | `sccache`: 588 ms | **249 ms** (1.9x) | **5.1 ms** (91x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6718 ms | 6195 ms | 6718 ms | Gradle `--build-cache`: 5917 ms | — | **8.9 ms** (757x) |

Total archived runs in [`history.json`](history.json): **104**.
