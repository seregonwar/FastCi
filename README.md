# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`d42b5e4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,503** (26x) | **22,870** (19x) | **1,299** (1.8x) MB/s | 474 MB/s | 89.8 -> **0.9 us** (101x) | 67.6 -> **5.6 ms** (**12x**) | 1x | 22.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,351** (24x) | **7,894** (8.0x) | **736** (1.28x) MB/s | 322 MB/s | 149.0 -> **1.5 us** (100x) | 155.2 -> **9.8 ms** (**16x**) | 1x | 49.9 MiB |
| **Linux x64 (GCC)** | ASM | **8,896** (20x) | **46,613** (13x) | **1,529** (2.1x) MB/s | 2,300 MB/s | 33.3 -> **1.2 us** (28x) | 22.1 -> **1.9 ms** (**11x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,104** (46x) | **12,542** (4.0x) | **874** (1.23x) MB/s | 2,369 MB/s | 44.4 -> **0.7 us** (66x) | 25.1 -> **1.9 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,317** (27x) | **14,688** (7.7x) | **1,150** (1.8x) MB/s | 217 MB/s | 52.2 -> **1.2 us** (44x) | 59.4 -> **5.5 ms** (**11x**) | 10x | 2.3 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,972** (21x) | **31,480** (11x) | **1,221** (2.1x) MB/s | 475 MB/s | 76.5 -> **4.4 us** (17x) | 404.8 -> **39.5 ms** (**10x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,972 MB/s**, SSE2 `find_byte` **31,480 MB/s**, statcache **76.5 -> 4.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **404.8 ms** to **39.5 ms** (**10.2x faster**, saving **730.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 624 ms | 109 ms | 352 ms | `ccache`: 107 ms | **128 ms** (2.8x) | **2.0 ms** (179x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 154 ms | 53 ms | 152 ms | `sccache`: n/a | **64 ms** (2.4x) | **3.2 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4413 ms | 4383 ms | 4413 ms | Gradle `--build-cache`: 3907 ms | — | **2.1 ms** (2112x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 390 ms | 141 ms | 371 ms | `ccache`: 138 ms | **158 ms** (2.3x) | **3.8 ms** (97x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 231 ms | 100 ms | 225 ms | `sccache`: n/a | **77 ms** (2.9x) | **4.0 ms** (56x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4792 ms | 4746 ms | 4792 ms | Gradle `--build-cache`: 4382 ms | — | **3.3 ms** (1448x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 572 ms | 146 ms | 442 ms | `ccache`: 147 ms | **236 ms** (1.9x) | **1.0 ms** (442x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 176 ms | 67 ms | 178 ms | `sccache`: 173 ms | **55 ms** (3.2x) | **2.0 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4455 ms | 4320 ms | 4455 ms | Gradle `--build-cache`: 4509 ms | — | **1.3 ms** (3427x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 390 ms | 152 ms | 394 ms | `ccache`: 147 ms | **130 ms** (3.0x) | **1.0 ms** (406x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 259 ms | 117 ms | 264 ms | `sccache`: 219 ms | **58 ms** (4.6x) | **1.9 ms** (140x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5453 ms | 5445 ms | 5453 ms | Gradle `--build-cache`: 4907 ms | — | **1.1 ms** (4958x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 974 ms | 239 ms | 887 ms | `ccache`: 332 ms | **254 ms** (3.5x) | **1.3 ms** (704x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 760 ms | 193 ms | 396 ms | `sccache`: 490 ms | **186 ms** (2.1x) | **2.8 ms** (140x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5092 ms | 4213 ms | 5092 ms | Gradle `--build-cache`: 4650 ms | — | **2.4 ms** (2095x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2298 ms | 306 ms | 2327 ms | `ccache`: 422 ms | **359 ms** (6.5x) | **7.1 ms** (326x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 514 ms | 238 ms | 520 ms | `sccache`: n/a | **199 ms** (2.6x) | **7.8 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8244 ms | 8125 ms | 8244 ms | Gradle `--build-cache`: 7497 ms | — | **14.2 ms** (582x) |

Total archived runs in [`history.json`](history.json): **11**.
