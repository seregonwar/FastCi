# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6181469`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,322** (20x) | **32,047** (16x) | **1,353** (3.0x) MB/s | 651 MB/s | 93.5 -> **1.8 us** (51x) | 103.9 -> **6.2 ms** (**17x**) | 1x | 21.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,348** (24x) | **7,902** (8.1x) | **733** (1.17x) MB/s | 288 MB/s | 154.8 -> **1.5 us** (102x) | 181.6 -> **16.0 ms** (**11x**) | 1x | 58.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,507** (21x) | **64,224** (17x) | **1,480** (2.0x) MB/s | 2,857 MB/s | 28.8 -> **0.4 us** (69x) | 16.7 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,941** (48x) | **12,755** (4.3x) | **879** (1.25x) MB/s | 2,177 MB/s | 45.0 -> **0.9 us** (52x) | 28.6 -> **2.1 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,394** (24x) | **10,417** (5.8x) | **1,216** (1.7x) MB/s | 1,251 MB/s | 63.8 -> **0.9 us** (68x) | 31.3 -> **7.9 ms** (**4.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,921** (21x) | **23,729** (10x) | **1,205** (2.0x) MB/s | 471 MB/s | 76.9 -> **4.2 us** (18x) | 387.4 -> **40.1 ms** (**9.7x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.8x -> 20.0x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,921 MB/s**, SSE2 `find_byte` **23,729 MB/s**, statcache **76.9 -> 4.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **387.4 ms** to **40.1 ms** (**9.7x faster**, saving **694.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 388 ms | 125 ms | 367 ms | `ccache`: 127 ms | **225 ms** (1.6x) | **2.2 ms** (169x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 174 ms | 68 ms | 213 ms | `sccache`: n/a | **69 ms** (3.1x) | **3.5 ms** (61x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3583 ms | 3510 ms | 3583 ms | Gradle `--build-cache`: 3279 ms | — | **2.5 ms** (1428x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 422 ms | 155 ms | 416 ms | `ccache`: 161 ms | **282 ms** (1.47x) | **3.8 ms** (110x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 271 ms | 112 ms | 254 ms | `sccache`: n/a | **85 ms** (3.0x) | **4.9 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5513 ms | 5559 ms | 5513 ms | Gradle `--build-cache`: 5330 ms | — | **4.3 ms** (1273x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 352 ms | 99 ms | 349 ms | `ccache`: 108 ms | **108 ms** (3.2x) | **0.7 ms** (537x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 157 ms | 54 ms | 150 ms | `sccache`: 125 ms | **49 ms** (3.1x) | **1.7 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3858 ms | 4087 ms | 3858 ms | Gradle `--build-cache`: 3722 ms | — | **0.8 ms** (4823x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 432 ms | 155 ms | 421 ms | `ccache`: 149 ms | **150 ms** (2.8x) | **1.3 ms** (321x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 263 ms | 115 ms | 260 ms | `sccache`: 237 ms | **60 ms** (4.3x) | **2.1 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5800 ms | 5570 ms | 5800 ms | Gradle `--build-cache`: 5453 ms | — | **1.3 ms** (4428x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 799 ms | 165 ms | 799 ms | `ccache`: 345 ms | **314 ms** (2.5x) | **2.6 ms** (303x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 518 ms | 187 ms | 489 ms | `sccache`: 610 ms | **215 ms** (2.3x) | **2.5 ms** (194x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5303 ms | 5188 ms | 5303 ms | Gradle `--build-cache`: 4426 ms | — | **5.3 ms** (1001x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2366 ms | 321 ms | 2414 ms | `ccache`: 420 ms | **2390 ms** (1.01x) | **7.9 ms** (304x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 525 ms | 246 ms | 515 ms | `sccache`: n/a | **213 ms** (2.4x) | **9.8 ms** (52x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8501 ms | 8270 ms | 8501 ms | Gradle `--build-cache`: 7551 ms | — | **14.3 ms** (592x) |

Total archived runs in [`history.json`](history.json): **41**.
