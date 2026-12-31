# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a606394`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,278** (26x) | **16,239** (17x) | **1,015** (1.9x) MB/s | 363 MB/s | 101.9 -> **11.3 us** (9.0x) | 86.0 -> **7.0 ms** (**12x**) | 1x | 17.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,461** (38x) | **12,062** (8.2x) | **937** (1.17x) MB/s | 421 MB/s | 78.2 -> **12.3 us** (6.4x) | 106.9 -> **9.0 ms** (**12x**) | 1x | 55.7 MiB |
| **Linux x64 (GCC)** | ASM | **7,897** (21x) | **39,185** (16x) | **1,269** (2.2x) MB/s | 1,770 MB/s | 47.5 -> **9.4 us** (5.0x) | 21.0 -> **2.7 ms** (**7.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **23,358** (54x) | **16,707** (5.5x) | **1,011** (1.25x) MB/s | 2,991 MB/s | 42.7 -> **6.4 us** (6.7x) | 9.4 -> **1.2 ms** (**8.1x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,768** (20x) | **15,404** (11x) | **751** (1.31x) MB/s | 488 MB/s | 70.6 -> **33.4 us** (2.1x) | 40.3 -> **5.8 ms** (**7.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,114** (21x) | **45,147** (13x) | **1,470** (2.0x) MB/s | 601 MB/s | 71.5 -> **22.5 us** (3.2x) | 462.9 -> **31.3 ms** (**15x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 4.9ms -> 7.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,114 MB/s**, SSE2 `find_byte` **45,147 MB/s**, statcache **71.5 -> 22.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **462.9 ms** to **31.3 ms** (**14.8x faster**, saving **863.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 524 ms | 138 ms | 497 ms | `ccache`: 137 ms · `sccache`: 154 ms | **165 ms** (3.0x) | **3.1 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 195 ms | 70 ms | 194 ms | `sccache`: 172 ms | **77 ms** (2.5x) | **4.7 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5563 ms | 5304 ms | 5563 ms | Gradle `--build-cache`: 4771 ms | — | **2.8 ms** (2023x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 255 ms | 87 ms | 254 ms | `ccache`: 83 ms · `sccache`: 95 ms | **112 ms** (2.3x) | **4.1 ms** (62x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 161 ms | 96 ms | 162 ms | `sccache`: 142 ms | **53 ms** (3.1x) | **3.2 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2780 ms | 2725 ms | 2780 ms | Gradle `--build-cache`: 2478 ms | — | **2.5 ms** (1112x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 549 ms | 160 ms | 558 ms | `ccache`: 163 ms · `sccache`: 187 ms | **155 ms** (3.6x) | **1.5 ms** (377x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 214 ms | 78 ms | 207 ms | `sccache`: 190 ms | **55 ms** (3.8x) | **2.3 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5857 ms | 5592 ms | 5857 ms | Gradle `--build-cache`: 5350 ms | — | **1.6 ms** (3571x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 249 ms | 94 ms | 311 ms | `ccache`: 75 ms · `sccache`: 85 ms | **69 ms** (4.5x) | **0.8 ms** (389x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 143 ms | 65 ms | 139 ms | `sccache`: 125 ms | **30 ms** (4.7x) | **1.2 ms** (114x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2483 ms | 2451 ms | 2483 ms | Gradle `--build-cache`: 2327 ms | — | **0.8 ms** (2921x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 744 ms | 180 ms | 886 ms | `ccache`: 317 ms · `sccache`: 250 ms | **303 ms** (2.9x) | **2.2 ms** (396x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 457 ms | 204 ms | 647 ms | `sccache`: 556 ms | **188 ms** (3.4x) | **2.8 ms** (234x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5635 ms | 5287 ms | 5635 ms | Gradle `--build-cache`: 5194 ms | — | **3.3 ms** (1723x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1604 ms | 217 ms | 1618 ms | `ccache`: 331 ms · `sccache`: 743 ms | **261 ms** (6.2x) | **6.1 ms** (266x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 405 ms | 206 ms | 414 ms | `sccache`: 513 ms | **167 ms** (2.5x) | **6.3 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5904 ms | 5812 ms | 5904 ms | Gradle `--build-cache`: 5478 ms | — | **10.2 ms** (581x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **198**.
