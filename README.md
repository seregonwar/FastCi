# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1ed5caa`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **6,932** (21x) | **14,345** (16x) | **1,019** (1.8x) MB/s | 352 MB/s | 141.6 -> **2.7 us** (53x) | 129.7 -> **9.8 ms** (**13x**) | 1x | 24.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,245** (24x) | **7,639** (7.6x) | **735** (1.23x) MB/s | 317 MB/s | 157.3 -> **1.3 us** (119x) | 158.2 -> **13.3 ms** (**12x**) | 1x | 54.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,309** (21x) | **62,851** (17x) | **1,450** (2.0x) MB/s | 2,686 MB/s | 29.1 -> **0.5 us** (61x) | 16.9 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,267** (46x) | **12,540** (4.2x) | **875** (1.23x) MB/s | 2,097 MB/s | 45.0 -> **0.7 us** (66x) | 87.3 -> **2.0 ms** (**43x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,467** (24x) | **16,416** (5.9x) | **1,198** (1.6x) MB/s | 1,459 MB/s | 42.3 -> **1.1 us** (39x) | 25.1 -> **4.7 ms** (**5.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,676** (21x) | **55,762** (14x) | **1,395** (3.1x) MB/s | 767 MB/s | 49.8 -> **2.6 us** (19x) | 429.4 -> **21.5 ms** (**20x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 31.6x -> 24.2x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,676 MB/s**, SSE2 `find_byte` **55,762 MB/s**, statcache **49.8 -> 2.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **429.4 ms** to **21.5 ms** (**20.0x faster**, saving **816.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 874 ms | 184 ms | 566 ms | `ccache`: 190 ms | **376 ms** (1.5x) | **3.4 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 232 ms | 87 ms | 230 ms | `sccache`: n/a | **87 ms** (2.6x) | **4.9 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 6017 ms | 5746 ms | 6017 ms | Gradle `--build-cache`: 5597 ms | — | **3.9 ms** (1527x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 380 ms | 271 ms | 374 ms | `ccache`: 138 ms | **270 ms** (1.39x) | **3.6 ms** (105x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 107 ms | 237 ms | `sccache`: n/a | **77 ms** (3.1x) | **4.6 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5150 ms | 5072 ms | 5150 ms | Gradle `--build-cache`: 4715 ms | — | **4.3 ms** (1206x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 106 ms | 355 ms | `ccache`: 107 ms | **111 ms** (3.2x) | **0.7 ms** (515x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 52 ms | 142 ms | `sccache`: 125 ms | **49 ms** (2.9x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3700 ms | 3917 ms | 3700 ms | Gradle `--build-cache`: 3600 ms | — | **0.8 ms** (4933x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 144 ms | 390 ms | `ccache`: 143 ms | **143 ms** (2.7x) | **1.0 ms** (386x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 104 ms | 239 ms | `sccache`: 217 ms | **55 ms** (4.3x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5150 ms | 5169 ms | 5150 ms | Gradle `--build-cache`: 4654 ms | — | **1.1 ms** (4517x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 582 ms | 145 ms | 655 ms | `ccache`: 239 ms | **218 ms** (3.0x) | **1.4 ms** (482x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 370 ms | 140 ms | 340 ms | `sccache`: 450 ms | **178 ms** (1.9x) | **2.3 ms** (148x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3528 ms | 3177 ms | 3528 ms | Gradle `--build-cache`: 2871 ms | — | **2.9 ms** (1217x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1302 ms | 213 ms | 1324 ms | `ccache`: 315 ms | **1395 ms** (0.95x) | **4.6 ms** (288x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 408 ms | 182 ms | 398 ms | `sccache`: n/a | **137 ms** (2.9x) | **4.7 ms** (85x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5328 ms | 5040 ms | 5328 ms | Gradle `--build-cache`: 4542 ms | — | **7.5 ms** (709x) |

Total archived runs in [`history.json`](history.json): **37**.
