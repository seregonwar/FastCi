# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`d9f5948`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,956** (21x) | **15,734** (15x) | **1,029** (1.8x) MB/s | 336 MB/s | 165.2 -> **21.1 us** (7.8x) | 118.6 -> **10.4 ms** (**11x**) | 1x | 24.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,274** (24x) | **7,997** (8.2x) | **736** (1.24x) MB/s | 282 MB/s | 174.3 -> **14.3 us** (12x) | 141.9 -> **11.0 ms** (**13x**) | 1x | 52.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,900** (21x) | **67,316** (17x) | **1,555** (2.0x) MB/s | 2,428 MB/s | 32.1 -> **4.1 us** (7.9x) | 25.4 -> **1.6 ms** (**16x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,262** (46x) | **12,532** (4.0x) | **875** (1.23x) MB/s | 2,262 MB/s | 50.0 -> **6.3 us** (7.9x) | 24.6 -> **2.2 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,568** (24x) | **11,472** (5.2x) | **564** (1.11x) MB/s | 1,059 MB/s | 71.3 -> **16.4 us** (4.3x) | 53.3 -> **6.5 ms** (**8.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,917** (21x) | **22,637** (15x) | **1,220** (2.1x) MB/s | 418 MB/s | 137.2 -> **58.3 us** (2.4x) | 522.3 -> **40.6 ms** (**13x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 7.3ms -> 10.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.7ms -> 40.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,917 MB/s**, SSE2 `find_byte` **22,637 MB/s**, statcache **137.2 -> 58.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **522.3 ms** to **40.6 ms** (**12.9x faster**, saving **963.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 556 ms | 161 ms | 542 ms | `ccache`: 163 ms · `sccache`: 184 ms | **383 ms** (1.42x) | **3.4 ms** (159x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 199 ms | 76 ms | 200 ms | `sccache`: 182 ms | **114 ms** (1.8x) | **4.5 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5798 ms | 5669 ms | 5798 ms | Gradle `--build-cache`: 4815 ms | — | **3.7 ms** (1550x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 376 ms | 136 ms | 369 ms | `ccache`: 131 ms · `sccache`: 150 ms | **280 ms** (1.31x) | **4.0 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 101 ms | 230 ms | `sccache`: 203 ms | **118 ms** (2.0x) | **5.4 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4830 ms | 4707 ms | 4830 ms | Gradle `--build-cache`: 4221 ms | — | **5.0 ms** (974x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 364 ms | 115 ms | 360 ms | `ccache`: 112 ms · `sccache`: 125 ms | **119 ms** (3.0x) | **0.9 ms** (391x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 170 ms | 58 ms | 164 ms | `sccache`: 136 ms | **76 ms** (2.2x) | **1.9 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3898 ms | 3944 ms | 3898 ms | Gradle `--build-cache`: 3796 ms | — | **0.9 ms** (4283x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 139 ms | 378 ms | `ccache`: 133 ms · `sccache`: 152 ms | **136 ms** (2.8x) | **1.1 ms** (353x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 222 ms | 100 ms | 219 ms | `sccache`: 192 ms | **111 ms** (2.0x) | **1.7 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4779 ms | 4792 ms | 4779 ms | Gradle `--build-cache`: 4346 ms | — | **1.2 ms** (3950x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1177 ms | 342 ms | 999 ms | `ccache`: 423 ms · `sccache`: 321 ms | **304 ms** (3.3x) | **2.3 ms** (433x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 469 ms | 168 ms | 422 ms | `sccache`: 574 ms | **370 ms** (1.14x) | **3.0 ms** (143x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5685 ms | 4137 ms | 5685 ms | Gradle `--build-cache`: 3955 ms | — | **4.1 ms** (1387x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2432 ms | 320 ms | 2343 ms | `ccache`: 450 ms · `sccache`: 1601 ms | **514 ms** (4.6x) | **10.9 ms** (215x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 536 ms | 251 ms | 561 ms | `sccache`: 757 ms | **333 ms** (1.7x) | **9.0 ms** (62x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8239 ms | 8162 ms | 8239 ms | Gradle `--build-cache`: 7449 ms | — | **16.5 ms** (498x) |

Total archived runs in [`history.json`](history.json): **99**.
