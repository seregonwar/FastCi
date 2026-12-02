# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`43430e1`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,847** (20x) | **19,980** (17x) | **1,316** (1.8x) MB/s | 440 MB/s | 124.7 -> **19.3 us** (6.5x) | 265.1 -> **8.1 ms** (**33x**) | 1x | 22.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,208** (24x) | **7,938** (7.8x) | **738** (1.21x) MB/s | 314 MB/s | 170.2 -> **15.8 us** (11x) | 151.8 -> **12.9 ms** (**12x**) | 1x | 55.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,596** (21x) | **64,199** (17x) | **1,481** (2.0x) MB/s | 2,817 MB/s | 32.2 -> **4.3 us** (7.6x) | 16.6 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,477** (47x) | **12,638** (4.0x) | **878** (1.24x) MB/s | 2,363 MB/s | 49.7 -> **6.1 us** (8.2x) | 24.1 -> **1.9 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,260** (24x) | **16,690** (6.1x) | **1,141** (1.6x) MB/s | 942 MB/s | 59.8 -> **14.7 us** (4.1x) | 58.8 -> **8.3 ms** (**7.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,909** (18x) | **51,948** (15x) | **1,303** (2.0x) MB/s | 551 MB/s | 80.0 -> **26.1 us** (3.1x) | 391.2 -> **27.4 ms** (**14x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 8.3ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,909 MB/s**, SSE2 `find_byte` **51,948 MB/s**, statcache **80.0 -> 26.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **391.2 ms** to **27.4 ms** (**14.3x faster**, saving **727.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 605 ms | 152 ms | 524 ms | `ccache`: 154 ms · `sccache`: 176 ms | **340 ms** (1.5x) | **3.2 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 182 ms | 70 ms | 187 ms | `sccache`: 169 ms | **108 ms** (1.7x) | **3.9 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4899 ms | 4816 ms | 4899 ms | Gradle `--build-cache`: 4253 ms | — | **3.0 ms** (1644x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 565 ms | 146 ms | 556 ms | `ccache`: 142 ms · `sccache`: 164 ms | **303 ms** (1.8x) | **4.2 ms** (131x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 244 ms | 107 ms | 242 ms | `sccache`: 215 ms | **139 ms** (1.7x) | **5.0 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5337 ms | 5180 ms | 5337 ms | Gradle `--build-cache`: 4853 ms | — | **4.1 ms** (1308x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 340 ms | 99 ms | 343 ms | `ccache`: 101 ms · `sccache`: 115 ms | **106 ms** (3.2x) | **0.7 ms** (476x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 143 ms | 49 ms | 136 ms | `sccache`: 124 ms | **68 ms** (2.0x) | **1.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4357 ms | 3638 ms | 4357 ms | Gradle `--build-cache`: 3798 ms | — | **0.8 ms** (5187x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 353 ms | 132 ms | 356 ms | `ccache`: 384 ms · `sccache`: 142 ms | **130 ms** (2.8x) | **1.0 ms** (343x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 212 ms | 123 ms | 212 ms | `sccache`: 182 ms | **96 ms** (2.2x) | **1.6 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4488 ms | 4457 ms | 4488 ms | Gradle `--build-cache`: 4064 ms | — | **1.2 ms** (3869x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1114 ms | 230 ms | 913 ms | `ccache`: 637 ms · `sccache`: 334 ms | **313 ms** (2.9x) | **2.4 ms** (379x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 523 ms | 258 ms | 569 ms | `sccache`: 593 ms | **352 ms** (1.6x) | **2.4 ms** (240x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5189 ms | 6118 ms | 5189 ms | Gradle `--build-cache`: 5327 ms | — | **3.7 ms** (1399x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1686 ms | 295 ms | 1694 ms | `ccache`: 387 ms · `sccache`: 1225 ms | **407 ms** (4.2x) | **7.0 ms** (241x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 477 ms | 216 ms | 531 ms | `sccache`: 652 ms | **299 ms** (1.8x) | **5.8 ms** (92x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7272 ms | 7337 ms | 7272 ms | Gradle `--build-cache`: 6672 ms | — | **9.6 ms** (755x) |

Total archived runs in [`history.json`](history.json): **96**.
