# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`608acbc`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,739** (20x) | **14,849** (15x) | **1,040** (1.8x) MB/s | 313 MB/s | 202.3 -> **22.9 us** (8.8x) | 136.8 -> **12.4 ms** (**11x**) | 1x | 26.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,220** (24x) | **7,948** (8.0x) | **736** (1.20x) MB/s | 301 MB/s | 174.5 -> **15.4 us** (11x) | 169.5 -> **15.1 ms** (**11x**) | 1x | 58.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,534** (21x) | **64,220** (17x) | **1,481** (2.0x) MB/s | 2,757 MB/s | 32.3 -> **4.2 us** (7.7x) | 16.2 -> **1.4 ms** (**12x**) | 1x | 13.5 MiB |
| **Linux ARM64 (GCC)** | ASM | **23,078** (50x) | **12,747** (4.0x) | **874** (1.23x) MB/s | 2,560 MB/s | 49.5 -> **6.1 us** (8.1x) | 24.2 -> **1.8 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,065** (20x) | **13,825** (5.6x) | **782** (1.7x) MB/s | 1,091 MB/s | 62.2 -> **14.5 us** (4.3x) | 60.6 -> **7.4 ms** (**8.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,025** (21x) | **42,164** (12x) | **1,462** (2.0x) MB/s | 587 MB/s | 83.9 -> **29.9 us** (2.8x) | 506.0 -> **33.4 ms** (**15x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 8.2ms -> 12.4ms
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 25.5x -> 19.6x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,025 MB/s**, SSE2 `find_byte` **42,164 MB/s**, statcache **83.9 -> 29.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **506.0 ms** to **33.4 ms** (**15.2x faster**, saving **945.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 622 ms | 176 ms | 598 ms | `ccache`: 188 ms · `sccache`: 210 ms | **413 ms** (1.45x) | **4.0 ms** (150x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 221 ms | 80 ms | 223 ms | `sccache`: 213 ms | **134 ms** (1.7x) | **4.8 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 6181 ms | 6098 ms | 6181 ms | Gradle `--build-cache`: 5333 ms | — | **3.8 ms** (1610x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 415 ms | 151 ms | 394 ms | `ccache`: 144 ms · `sccache`: 167 ms | **319 ms** (1.23x) | **4.2 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 249 ms | 114 ms | 249 ms | `sccache`: 227 ms | **159 ms** (1.6x) | **6.4 ms** (39x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5495 ms | 5447 ms | 5495 ms | Gradle `--build-cache`: 4958 ms | — | **4.6 ms** (1202x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 345 ms | 101 ms | 348 ms | `ccache`: 108 ms · `sccache`: 121 ms | **110 ms** (3.2x) | **0.8 ms** (457x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 52 ms | 141 ms | `sccache`: 125 ms | **69 ms** (2.0x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4236 ms | 4086 ms | 4236 ms | Gradle `--build-cache`: 3402 ms | — | **0.9 ms** (4869x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 349 ms | 135 ms | 345 ms | `ccache`: 122 ms · `sccache`: 138 ms | **127 ms** (2.7x) | **1.1 ms** (311x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 216 ms | 98 ms | 212 ms | `sccache`: 185 ms | **87 ms** (2.4x) | **1.7 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4508 ms | 4422 ms | 4508 ms | Gradle `--build-cache`: 4004 ms | — | **1.2 ms** (3757x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 910 ms | 199 ms | 833 ms | `ccache`: 383 ms · `sccache`: 319 ms | **394 ms** (2.1x) | **4.1 ms** (203x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 413 ms | 207 ms | 504 ms | `sccache`: 551 ms | **334 ms** (1.5x) | **5.3 ms** (94x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5803 ms | 4191 ms | 5803 ms | Gradle `--build-cache`: 5624 ms | — | **3.2 ms** (1791x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1705 ms | 263 ms | 1660 ms | `ccache`: 712 ms · `sccache`: 1165 ms | **1731 ms** (0.96x) | **7.1 ms** (232x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 443 ms | 209 ms | 425 ms | `sccache`: 616 ms | **893 ms** (0.48x) | **6.5 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6168 ms | 6297 ms | 6168 ms | Gradle `--build-cache`: 5705 ms | — | **11.2 ms** (553x) |

Total archived runs in [`history.json`](history.json): **92**.
