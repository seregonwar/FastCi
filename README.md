# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`aa3c306`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,531** (24x) | **17,375** (16x) | **1,049** (1.7x) MB/s | 383 MB/s | 94.3 -> **13.0 us** (7.2x) | 85.1 -> **6.8 ms** (**13x**) | 1x | 18.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,381** (24x) | **8,062** (8.1x) | **736** (1.23x) MB/s | 299 MB/s | 102.8 -> **18.4 us** (5.6x) | 136.2 -> **11.5 ms** (**12x**) | 1x | 54.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,488** (21x) | **64,200** (18x) | **1,460** (2.0x) MB/s | 2,595 MB/s | 33.8 -> **4.9 us** (6.9x) | 11.0 -> **1.3 ms** (**8.6x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,821** (45x) | **12,537** (4.0x) | **874** (1.24x) MB/s | 2,315 MB/s | 52.2 -> **8.2 us** (6.4x) | 16.1 -> **2.2 ms** (**7.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,440** (20x) | **18,750** (6.1x) | **1,307** (1.8x) MB/s | 1,092 MB/s | 50.6 -> **10.7 us** (4.7x) | 27.5 -> **5.1 ms** (**5.4x**) | 10x | 2.7 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,682** (19x) | **6,461** (4.6x) | **1,112** (2.0x) MB/s | 459 MB/s | 86.0 -> **23.6 us** (3.6x) | 448.0 -> **42.6 ms** (**11x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,682 MB/s**, SSE2 `find_byte` **6,461 MB/s**, statcache **86.0 -> 23.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **448.0 ms** to **42.6 ms** (**10.5x faster**, saving **810.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 529 ms | 141 ms | 521 ms | `ccache`: 141 ms · `sccache`: 158 ms | **165 ms** (3.2x) | **2.7 ms** (192x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 181 ms | 66 ms | 182 ms | `sccache`: 166 ms | **118 ms** (1.5x) | **4.0 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5335 ms | 4966 ms | 5335 ms | Gradle `--build-cache`: 4637 ms | — | **3.1 ms** (1738x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 538 ms | 135 ms | 378 ms | `ccache`: 133 ms · `sccache`: 153 ms | **178 ms** (2.1x) | **4.1 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 229 ms | 104 ms | 229 ms | `sccache`: 194 ms | **158 ms** (1.46x) | **4.7 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5417 ms | 5116 ms | 5417 ms | Gradle `--build-cache`: 4485 ms | — | **4.3 ms** (1257x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 353 ms | 105 ms | 349 ms | `ccache`: 104 ms · `sccache`: 117 ms | **100 ms** (3.5x) | **0.9 ms** (401x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 154 ms | 56 ms | 150 ms | `sccache`: 127 ms | **79 ms** (1.9x) | **1.6 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4078 ms | 4157 ms | 4078 ms | Gradle `--build-cache`: 3614 ms | — | **0.8 ms** (4973x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 411 ms | 148 ms | 397 ms | `ccache`: 144 ms · `sccache`: 159 ms | **135 ms** (2.9x) | **1.2 ms** (320x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 242 ms | 107 ms | 238 ms | `sccache`: 217 ms | **141 ms** (1.7x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5142 ms | 5287 ms | 5142 ms | Gradle `--build-cache`: 4931 ms | — | **1.3 ms** (4081x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 400 ms | 132 ms | 419 ms | `ccache`: 259 ms · `sccache`: 187 ms | **138 ms** (3.0x) | **2.3 ms** (186x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 368 ms | 142 ms | 334 ms | `sccache`: 338 ms | **247 ms** (1.35x) | **2.2 ms** (154x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3363 ms | 3510 ms | 3363 ms | Gradle `--build-cache`: 2484 ms | — | **2.2 ms** (1557x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2034 ms | 262 ms | 2006 ms | `ccache`: 357 ms · `sccache`: 935 ms | **312 ms** (6.4x) | **7.0 ms** (287x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 514 ms | 245 ms | 508 ms | `sccache`: 630 ms | **377 ms** (1.35x) | **6.5 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7772 ms | 7630 ms | 7772 ms | Gradle `--build-cache`: 7158 ms | — | **11.1 ms** (701x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **157**.
