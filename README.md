# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c09dd52`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,998** (21x) | **20,012** (17x) | **1,327** (1.8x) MB/s | 446 MB/s | 111.7 -> **1.9 us** (58x) | 107.2 -> **7.7 ms** (**14x**) | 1x | 21.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,277** (24x) | **7,866** (7.9x) | **738** (1.21x) MB/s | 309 MB/s | 154.2 -> **1.3 us** (123x) | 154.9 -> **13.1 ms** (**12x**) | 1x | 52.6 MiB |
| **Linux x64 (GCC)** | ASM | **8,562** (21x) | **34,692** (10x) | **1,244** (1.9x) MB/s | 2,168 MB/s | 34.5 -> **0.5 us** (63x) | 18.5 -> **1.8 ms** (**10x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,061** (48x) | **12,633** (4.3x) | **877** (1.24x) MB/s | 2,430 MB/s | 44.8 -> **0.7 us** (67x) | 19.1 -> **1.9 ms** (**10.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,362** (25x) | **14,052** (10x) | **696** (1.37x) MB/s | 349 MB/s | 50.5 -> **1.2 us** (43x) | 54.4 -> **10.5 ms** (**5.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,997** (21x) | **31,080** (11x) | **1,210** (2.0x) MB/s | 497 MB/s | 75.9 -> **4.7 us** (16x) | 475.4 -> **41.6 ms** (**11x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.6x
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.5ms -> 7.7ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.5ms -> 10.5ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.9ms -> 41.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,997 MB/s**, SSE2 `find_byte` **31,080 MB/s**, statcache **75.9 -> 4.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **475.4 ms** to **41.6 ms** (**11.4x faster**, saving **867.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 470 ms | 143 ms | 438 ms | `ccache`: 144 ms | **171 ms** (2.6x) | **2.5 ms** (174x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 176 ms | 67 ms | 176 ms | `sccache`: n/a | **71 ms** (2.5x) | **3.7 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4636 ms | 4588 ms | 4636 ms | Gradle `--build-cache`: 4270 ms | — | **3.0 ms** (1545x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 431 ms | 135 ms | 396 ms | `ccache`: 134 ms | **497 ms** (0.80x) | **3.5 ms** (114x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 226 ms | 102 ms | 223 ms | `sccache`: n/a | **75 ms** (3.0x) | **4.3 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4847 ms | 4699 ms | 4847 ms | Gradle `--build-cache`: 4371 ms | — | **3.7 ms** (1317x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 494 ms | 138 ms | 499 ms | `ccache`: 133 ms | **120 ms** (4.2x) | **0.8 ms** (608x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 170 ms | 62 ms | 170 ms | `sccache`: 145 ms | **53 ms** (3.2x) | **1.9 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5267 ms | 5246 ms | 5267 ms | Gradle `--build-cache`: 4908 ms | — | **0.9 ms** (5663x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 131 ms | 359 ms | `ccache`: 132 ms | **116 ms** (3.1x) | **0.9 ms** (394x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 212 ms | 98 ms | 208 ms | `sccache`: 181 ms | **53 ms** (3.9x) | **1.7 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4523 ms | 4509 ms | 4523 ms | Gradle `--build-cache`: 4158 ms | — | **1.1 ms** (4150x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1118 ms | 225 ms | 886 ms | `ccache`: 448 ms | **276 ms** (3.2x) | **2.6 ms** (334x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 675 ms | 228 ms | 508 ms | `sccache`: 762 ms | **248 ms** (2.1x) | **3.8 ms** (133x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7105 ms | 7222 ms | 7105 ms | Gradle `--build-cache`: 7054 ms | — | **2.6 ms** (2765x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2253 ms | 306 ms | 2243 ms | `ccache`: 435 ms | **2335 ms** (0.96x) | **9.3 ms** (242x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 505 ms | 234 ms | 509 ms | `sccache`: n/a | **197 ms** (2.6x) | **8.4 ms** (61x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8086 ms | 7906 ms | 8086 ms | Gradle `--build-cache`: 7364 ms | — | **15.6 ms** (519x) |

Total archived runs in [`history.json`](history.json): **30**.
