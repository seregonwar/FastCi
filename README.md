# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6a2640b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,958** (21x) | **20,037** (17x) | **1,327** (1.8x) MB/s | 449 MB/s | 116.0 -> **1.9 us** (60x) | 109.1 -> **7.7 ms** (**14x**) | 1x | 27.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,342** (24x) | **7,913** (8.2x) | **739** (1.23x) MB/s | 283 MB/s | 156.9 -> **1.2 us** (127x) | 146.5 -> **12.4 ms** (**12x**) | 1x | 54.0 MiB |
| **Linux x64 (GCC)** | ASM | **6,924** (20x) | **36,009** (15x) | **1,142** (2.0x) MB/s | 1,776 MB/s | 42.8 -> **1.7 us** (26x) | 21.0 -> **2.6 ms** (**8.2x**) | 1x | 14.2 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,239** (47x) | **12,646** (4.1x) | **870** (1.23x) MB/s | 2,279 MB/s | 44.5 -> **0.7 us** (66x) | 29.7 -> **2.1 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,385** (25x) | **14,388** (5.6x) | **739** (1.01x) MB/s | 1,050 MB/s | 50.8 -> **1.0 us** (50x) | 31.4 -> **5.6 ms** (**5.7x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,139** (21x) | **36,232** (14x) | **725** (1.27x) MB/s | 477 MB/s | 70.5 -> **4.7 us** (15x) | 535.5 -> **43.6 ms** (**12x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 17.6ms -> 43.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,139 MB/s**, SSE2 `find_byte` **36,232 MB/s**, statcache **70.5 -> 4.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **535.5 ms** to **43.6 ms** (**12.3x faster**, saving **983.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 505 ms | 146 ms | 444 ms | `ccache`: 156 ms | **162 ms** (2.7x) | **2.4 ms** (187x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 176 ms | 66 ms | 176 ms | `sccache`: n/a | **70 ms** (2.5x) | **3.7 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4473 ms | 4406 ms | 4473 ms | Gradle `--build-cache`: 4130 ms | — | **2.8 ms** (1581x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 384 ms | 143 ms | 495 ms | `ccache`: 137 ms | **164 ms** (3.0x) | **3.3 ms** (151x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 236 ms | 106 ms | 232 ms | `sccache`: n/a | **75 ms** (3.1x) | **4.3 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4992 ms | 5032 ms | 4992 ms | Gradle `--build-cache`: 4626 ms | — | **3.8 ms** (1314x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 567 ms | 184 ms | 583 ms | `ccache`: 182 ms | **198 ms** (3.0x) | **1.2 ms** (498x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 213 ms | 81 ms | 217 ms | `sccache`: 212 ms | **63 ms** (3.5x) | **2.5 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5499 ms | 5210 ms | 5499 ms | Gradle `--build-cache`: 5051 ms | — | **1.6 ms** (3480x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 411 ms | 151 ms | 404 ms | `ccache`: 147 ms | **132 ms** (3.1x) | **1.0 ms** (408x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 242 ms | 108 ms | 244 ms | `sccache`: 212 ms | **56 ms** (4.4x) | **1.8 ms** (139x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5222 ms | 5209 ms | 5222 ms | Gradle `--build-cache`: 4743 ms | — | **1.1 ms** (4835x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 892 ms | 208 ms | 907 ms | `ccache`: 391 ms | **210 ms** (4.3x) | **1.3 ms** (677x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 476 ms | 193 ms | 652 ms | `sccache`: 537 ms | **219 ms** (3.0x) | **3.4 ms** (191x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5851 ms | 6902 ms | 5851 ms | Gradle `--build-cache`: 5253 ms | — | **2.8 ms** (2090x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2151 ms | 315 ms | 2126 ms | `ccache`: 411 ms | **342 ms** (6.2x) | **6.4 ms** (331x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 550 ms | 249 ms | 557 ms | `sccache`: n/a | **237 ms** (2.4x) | **7.2 ms** (77x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7878 ms | 7471 ms | 7878 ms | Gradle `--build-cache`: 7187 ms | — | **11.7 ms** (674x) |

Total archived runs in [`history.json`](history.json): **13**.
