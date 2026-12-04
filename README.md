# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8405960`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,716** (21x) | **29,151** (16x) | **1,231** (2.9x) MB/s | 619 MB/s | 111.9 -> **13.2 us** (8.5x) | 83.9 -> **6.0 ms** (**14x**) | 1x | 21.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,485** (24x) | **7,782** (7.8x) | **735** (1.22x) MB/s | 294 MB/s | 170.2 -> **13.4 us** (13x) | 140.8 -> **14.9 ms** (**9.4x**) | 1x | 54.8 MiB |
| **Linux x64 (GCC)** | ASM | **7,317** (21x) | **41,970** (15x) | **1,145** (2.0x) MB/s | 2,021 MB/s | 43.2 -> **6.5 us** (6.6x) | 19.1 -> **2.0 ms** (**9.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,641** (47x) | **12,631** (4.0x) | **876** (1.24x) MB/s | 2,398 MB/s | 52.6 -> **8.2 us** (6.4x) | 16.4 -> **2.2 ms** (**7.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,339** (21x) | **16,484** (5.9x) | **1,000** (1.37x) MB/s | 505 MB/s | 61.6 -> **12.3 us** (5.0x) | 52.0 -> **8.1 ms** (**6.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,043** (21x) | **31,571** (11x) | **1,218** (2.0x) MB/s | 476 MB/s | 114.3 -> **36.8 us** (3.1x) | 507.4 -> **41.7 ms** (**12x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 8.1ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 29.3ms -> 41.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,043 MB/s**, SSE2 `find_byte` **31,571 MB/s**, statcache **114.3 -> 36.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **507.4 ms** to **41.7 ms** (**12.2x faster**, saving **931.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 927 ms | 138 ms | 418 ms | `ccache`: 140 ms · `sccache`: 151 ms | **158 ms** (2.6x) | **2.7 ms** (154x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 171 ms | 65 ms | 171 ms | `sccache`: 177 ms | **125 ms** (1.36x) | **3.7 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3925 ms | 3882 ms | 3925 ms | Gradle `--build-cache`: 3649 ms | — | **2.9 ms** (1340x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 435 ms | 164 ms | 365 ms | `ccache`: 137 ms · `sccache`: 156 ms | **178 ms** (2.1x) | **5.0 ms** (73x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 240 ms | 107 ms | 239 ms | `sccache`: 210 ms | **168 ms** (1.42x) | **4.6 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5087 ms | 4959 ms | 5087 ms | Gradle `--build-cache`: 4628 ms | — | **3.9 ms** (1304x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 496 ms | 138 ms | 494 ms | `ccache`: 137 ms · `sccache`: 158 ms | **126 ms** (3.9x) | **1.1 ms** (433x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 191 ms | 69 ms | 192 ms | `sccache`: 168 ms | **102 ms** (1.9x) | **2.4 ms** (79x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5342 ms | 4816 ms | 5342 ms | Gradle `--build-cache`: 4815 ms | — | **1.1 ms** (4856x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 375 ms | 141 ms | 384 ms | `ccache`: 140 ms · `sccache`: 157 ms | **132 ms** (2.9x) | **1.2 ms** (322x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 243 ms | 107 ms | 240 ms | `sccache`: 212 ms | **140 ms** (1.7x) | **1.9 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5256 ms | 5119 ms | 5256 ms | Gradle `--build-cache`: 4720 ms | — | **1.2 ms** (4308x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 991 ms | 215 ms | 1215 ms | `ccache`: 445 ms · `sccache`: 325 ms | **418 ms** (2.9x) | **2.2 ms** (547x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 639 ms | 200 ms | 553 ms | `sccache`: 610 ms | **458 ms** (1.21x) | **5.6 ms** (98x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 11691 ms | 6887 ms | 11691 ms | Gradle `--build-cache`: 5288 ms | — | **3.7 ms** (3160x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2244 ms | 285 ms | 2229 ms | `ccache`: 439 ms · `sccache`: 1521 ms | **342 ms** (6.5x) | **9.5 ms** (235x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 1177 ms | 442 ms | 1342 ms | `sccache`: 761 ms | **393 ms** (3.4x) | **10.1 ms** (134x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8290 ms | 8126 ms | 8290 ms | Gradle `--build-cache`: 7508 ms | — | **16.1 ms** (515x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **135**.
