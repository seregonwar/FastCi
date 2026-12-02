# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`35eb94a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,523** (26x) | **22,676** (19x) | **1,310** (1.8x) MB/s | 488 MB/s | 90.8 -> **12.0 us** (7.6x) | 71.4 -> **6.7 ms** (**11x**) | 1x | 25.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,118** (24x) | **7,500** (7.6x) | **730** (1.23x) MB/s | 283 MB/s | 170.2 -> **16.6 us** (10x) | 163.7 -> **12.6 ms** (**13x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,302** (20x) | **57,868** (16x) | **1,451** (2.0x) MB/s | 2,658 MB/s | 44.5 -> **4.1 us** (11x) | 16.5 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,654** (47x) | **12,553** (4.0x) | **877** (1.24x) MB/s | 2,102 MB/s | 49.6 -> **6.3 us** (7.9x) | 20.7 -> **2.1 ms** (**9.8x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,072** (22x) | **9,160** (5.4x) | **428** (0.98x) MB/s | 849 MB/s | 100.4 -> **35.4 us** (2.8x) | 57.1 -> **9.3 ms** (**6.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,180** (21x) | **45,819** (13x) | **1,473** (2.0x) MB/s | 593 MB/s | 79.4 -> **28.6 us** (2.8x) | 382.0 -> **26.7 ms** (**14x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,180 MB/s**, SSE2 `find_byte` **45,819 MB/s**, statcache **79.4 -> 28.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **382.0 ms** to **26.7 ms** (**14.3x faster**, saving **710.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 603 ms | 106 ms | 351 ms | `ccache`: 108 ms | **238 ms** (1.47x) | **2.2 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 52 ms | 143 ms | `sccache`: n/a | **88 ms** (1.6x) | **3.6 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3984 ms | 3749 ms | 3984 ms | Gradle `--build-cache`: 3758 ms | — | **2.0 ms** (1972x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 973 ms | 356 ms | 735 ms | `ccache`: 160 ms | **311 ms** (2.4x) | **4.8 ms** (153x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 115 ms | 251 ms | `sccache`: n/a | **131 ms** (1.9x) | **5.2 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5173 ms | 5136 ms | 5173 ms | Gradle `--build-cache`: 4670 ms | — | **4.8 ms** (1073x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 108 ms | 350 ms | `ccache`: 106 ms | **114 ms** (3.1x) | **0.8 ms** (467x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 150 ms | 54 ms | 152 ms | `sccache`: 129 ms | **72 ms** (2.1x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4022 ms | 3919 ms | 4022 ms | Gradle `--build-cache`: 3466 ms | — | **0.8 ms** (4788x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 391 ms | 144 ms | 397 ms | `ccache`: 144 ms | **147 ms** (2.7x) | **1.2 ms** (339x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 106 ms | 237 ms | `sccache`: 219 ms | **106 ms** (2.2x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5116 ms | 5023 ms | 5116 ms | Gradle `--build-cache`: 4661 ms | — | **1.2 ms** (4228x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 885 ms | 163 ms | 730 ms | `ccache`: 285 ms | **255 ms** (2.9x) | **1.9 ms** (386x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 459 ms | 147 ms | 364 ms | `sccache`: 421 ms | **321 ms** (1.13x) | **2.9 ms** (125x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7485 ms | 7398 ms | 7485 ms | Gradle `--build-cache`: 7110 ms | — | **5.4 ms** (1376x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1655 ms | 243 ms | 1745 ms | `ccache`: 320 ms | **1721 ms** (1.01x) | **7.4 ms** (235x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 425 ms | 200 ms | 423 ms | `sccache`: n/a | **261 ms** (1.6x) | **6.6 ms** (64x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6144 ms | 6086 ms | 6144 ms | Gradle `--build-cache`: 5624 ms | — | **11.3 ms** (545x) |

Total archived runs in [`history.json`](history.json): **73**.
