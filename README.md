# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2e20d9d`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,465** (21x) | **28,659** (16x) | **1,185** (3.0x) MB/s | 609 MB/s | 112.4 -> **17.8 us** (6.3x) | 96.0 -> **7.3 ms** (**13x**) | 1x | 28.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,280** (24x) | **8,013** (8.3x) | **739** (1.21x) MB/s | 328 MB/s | 177.1 -> **13.8 us** (13x) | 176.0 -> **13.7 ms** (**13x**) | 1x | 59.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,526** (21x) | **64,182** (18x) | **1,481** (2.0x) MB/s | 2,911 MB/s | 32.1 -> **4.3 us** (7.5x) | 18.3 -> **1.4 ms** (**13x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,808** (48x) | **12,665** (4.1x) | **876** (1.24x) MB/s | 2,353 MB/s | 49.9 -> **6.2 us** (8.1x) | 25.6 -> **1.9 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,800** (24x) | **5,522** (5.2x) | **630** (1.19x) MB/s | 896 MB/s | 66.1 -> **18.1 us** (3.6x) | 69.3 -> **11.4 ms** (**6.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,142** (21x) | **45,045** (13x) | **1,468** (2.0x) MB/s | 621 MB/s | 84.9 -> **32.4 us** (2.6x) | 590.4 -> **26.7 ms** (**22x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 11.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,142 MB/s**, SSE2 `find_byte` **45,045 MB/s**, statcache **84.9 -> 32.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **590.4 ms** to **26.7 ms** (**22.1x faster**, saving **1127.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 414 ms | 143 ms | 403 ms | `ccache`: 146 ms · `sccache`: 156 ms | **283 ms** (1.43x) | **2.8 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 178 ms | 67 ms | 178 ms | `sccache`: 170 ms | **100 ms** (1.8x) | **3.7 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4150 ms | 3978 ms | 4150 ms | Gradle `--build-cache`: 3556 ms | — | **2.8 ms** (1498x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 451 ms | 135 ms | 425 ms | `ccache`: 133 ms · `sccache`: 150 ms | **281 ms** (1.5x) | **4.0 ms** (105x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 103 ms | 229 ms | `sccache`: 199 ms | **113 ms** (2.0x) | **4.7 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4812 ms | 4621 ms | 4812 ms | Gradle `--build-cache`: 4364 ms | — | **3.9 ms** (1247x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 102 ms | 350 ms | `ccache`: 109 ms · `sccache`: 116 ms | **107 ms** (3.3x) | **0.7 ms** (480x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 145 ms | 52 ms | 143 ms | `sccache`: 113 ms | **67 ms** (2.1x) | **1.6 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3999 ms | 3862 ms | 3999 ms | Gradle `--build-cache`: 3571 ms | — | **0.8 ms** (4877x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 141 ms | 363 ms | `ccache`: 136 ms · `sccache`: 151 ms | **144 ms** (2.5x) | **1.1 ms** (333x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 106 ms | 241 ms | `sccache`: 216 ms | **86 ms** (2.8x) | **1.9 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5128 ms | 5266 ms | 5128 ms | Gradle `--build-cache`: 4682 ms | — | **1.2 ms** (4169x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1311 ms | 402 ms | 1232 ms | `ccache`: 605 ms · `sccache`: 406 ms | **662 ms** (1.9x) | **2.2 ms** (565x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 796 ms | 241 ms | 611 ms | `sccache`: 792 ms | **491 ms** (1.25x) | **3.4 ms** (180x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9475 ms | 8692 ms | 9475 ms | Gradle `--build-cache`: 10872 ms | — | **5.1 ms** (1858x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1897 ms | 268 ms | 1891 ms | `ccache`: 374 ms · `sccache`: 1280 ms | **415 ms** (4.6x) | **7.7 ms** (246x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 458 ms | 201 ms | 449 ms | `sccache`: 680 ms | **308 ms** (1.46x) | **6.8 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6789 ms | 6318 ms | 6789 ms | Gradle `--build-cache`: 5897 ms | — | **15.0 ms** (451x) |

Total archived runs in [`history.json`](history.json): **98**.
