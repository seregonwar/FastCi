# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`21d6870`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,988** (21x) | **18,439** (16x) | **1,323** (1.8x) MB/s | 457 MB/s | 113.3 -> **2.2 us** (52x) | 109.2 -> **7.0 ms** (**16x**) | 1x | 21.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,731** (25x) | **8,067** (8.2x) | **738** (1.21x) MB/s | 296 MB/s | 153.3 -> **1.6 us** (94x) | 160.9 -> **13.4 ms** (**12x**) | 1x | 53.1 MiB |
| **Linux x64 (GCC)** | ASM | **7,923** (21x) | **37,555** (13x) | **1,263** (2.1x) MB/s | 1,794 MB/s | 38.4 -> **1.4 us** (28x) | 21.7 -> **2.5 ms** (**8.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,893** (48x) | **12,654** (4.3x) | **875** (1.23x) MB/s | 2,255 MB/s | 45.6 -> **0.7 us** (68x) | 27.7 -> **1.9 ms** (**15x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,224** (22x) | **14,286** (5.7x) | **1,226** (1.8x) MB/s | 1,160 MB/s | 51.6 -> **1.2 us** (42x) | 72.1 -> **6.6 ms** (**11x**) | 10x | 2.3 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,325** (21x) | **65,395** (15x) | **1,495** (3.1x) MB/s | 791 MB/s | 49.4 -> **2.8 us** (17x) | 424.8 -> **27.5 ms** (**15x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.4ms -> 6.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,325 MB/s**, SSE2 `find_byte` **65,395 MB/s**, statcache **49.4 -> 2.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **424.8 ms** to **27.5 ms** (**15.4x faster**, saving **794.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 620 ms | 151 ms | 798 ms | `ccache`: 158 ms | **175 ms** (4.6x) | **2.5 ms** (324x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 181 ms | 69 ms | 182 ms | `sccache`: n/a | **71 ms** (2.6x) | **3.7 ms** (50x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4635 ms | 4618 ms | 4635 ms | Gradle `--build-cache`: 4035 ms | — | **2.8 ms** (1644x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 382 ms | 139 ms | 368 ms | `ccache`: 139 ms | **161 ms** (2.3x) | **3.3 ms** (111x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 231 ms | 232 ms | 237 ms | `sccache`: n/a | **190 ms** (1.25x) | **4.3 ms** (55x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5263 ms | 5035 ms | 5263 ms | Gradle `--build-cache`: 4514 ms | — | **4.3 ms** (1233x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 552 ms | 163 ms | 550 ms | `ccache`: 164 ms | **149 ms** (3.7x) | **1.1 ms** (514x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 197 ms | 75 ms | 200 ms | `sccache`: 183 ms | **58 ms** (3.5x) | **2.4 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5933 ms | 5230 ms | 5933 ms | Gradle `--build-cache`: 5011 ms | — | **1.5 ms** (3982x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 402 ms | 149 ms | 379 ms | `ccache`: 139 ms | **128 ms** (3.0x) | **0.9 ms** (407x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 226 ms | 102 ms | 228 ms | `sccache`: 200 ms | **55 ms** (4.2x) | **1.8 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5167 ms | 4864 ms | 5167 ms | Gradle `--build-cache`: 4615 ms | — | **1.1 ms** (4784x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 781 ms | 168 ms | 671 ms | `ccache`: 264 ms | **196 ms** (3.4x) | **1.4 ms** (473x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 524 ms | 170 ms | 475 ms | `sccache`: 730 ms | **222 ms** (2.1x) | **2.5 ms** (192x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4656 ms | 5106 ms | 4656 ms | Gradle `--build-cache`: 3800 ms | — | **2.3 ms** (2060x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1267 ms | 212 ms | 1240 ms | `ccache`: 419 ms | **238 ms** (5.2x) | **3.8 ms** (330x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 341 ms | 170 ms | 380 ms | `sccache`: n/a | **154 ms** (2.5x) | **4.2 ms** (91x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4834 ms | 4679 ms | 4834 ms | Gradle `--build-cache`: 4698 ms | — | **6.4 ms** (752x) |

Total archived runs in [`history.json`](history.json): **15**.
