# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e3a640b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,906** (20x) | **19,705** (17x) | **1,315** (1.8x) MB/s | 465 MB/s | 114.5 -> **2.1 us** (55x) | 91.2 -> **8.5 ms** (**11x**) | 1x | 20.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,339** (24x) | **7,397** (7.5x) | **736** (1.18x) MB/s | 319 MB/s | 156.7 -> **1.4 us** (112x) | 158.5 -> **11.8 ms** (**13x**) | 1x | 51.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,916** (20x) | **46,522** (13x) | **1,439** (1.9x) MB/s | 2,259 MB/s | 33.5 -> **1.4 us** (25x) | 19.0 -> **2.2 ms** (**8.6x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,501** (47x) | **12,607** (4.3x) | **879** (1.24x) MB/s | 2,341 MB/s | 44.5 -> **0.7 us** (67x) | 23.3 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,583** (21x) | **10,204** (24x) | **1,215** (1.7x) MB/s | 1,037 MB/s | 46.7 -> **1.1 us** (41x) | 31.3 -> **4.9 ms** (**6.4x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,139** (21x) | **57,061** (15x) | **1,351** (3.0x) MB/s | 698 MB/s | 59.0 -> **2.6 us** (23x) | 365.1 -> **31.2 ms** (**12x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.6x -> 20.4x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.1ms -> 8.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,139 MB/s**, SSE2 `find_byte` **57,061 MB/s**, statcache **59.0 -> 2.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **365.1 ms** to **31.2 ms** (**11.7x faster**, saving **667.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 601 ms | 149 ms | 438 ms | `ccache`: 149 ms | **286 ms** (1.5x) | **2.8 ms** (158x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 188 ms | 129 ms | 180 ms | `sccache`: n/a | **72 ms** (2.5x) | **3.9 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4464 ms | 4614 ms | 4464 ms | Gradle `--build-cache`: 4180 ms | — | **3.1 ms** (1454x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 432 ms | 130 ms | 390 ms | `ccache`: 129 ms | **246 ms** (1.6x) | **3.3 ms** (119x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 221 ms | 100 ms | 217 ms | `sccache`: n/a | **73 ms** (3.0x) | **4.1 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4625 ms | 4407 ms | 4625 ms | Gradle `--build-cache`: 4139 ms | — | **3.4 ms** (1364x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 438 ms | 147 ms | 505 ms | `ccache`: 149 ms | **164 ms** (3.1x) | **1.1 ms** (472x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 67 ms | 172 ms | `sccache`: 166 ms | **54 ms** (3.2x) | **2.1 ms** (80x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4591 ms | 4285 ms | 4591 ms | Gradle `--build-cache`: 4060 ms | — | **1.3 ms** (3505x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 389 ms | 144 ms | 379 ms | `ccache`: 142 ms | **143 ms** (2.6x) | **0.9 ms** (398x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 104 ms | 237 ms | `sccache`: 211 ms | **55 ms** (4.3x) | **1.8 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5308 ms | 5226 ms | 5308 ms | Gradle `--build-cache`: 4828 ms | — | **1.1 ms** (4739x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 721 ms | 208 ms | 652 ms | `ccache`: 350 ms | **276 ms** (2.4x) | **1.4 ms** (456x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 693 ms | 284 ms | 551 ms | `sccache`: 447 ms | **205 ms** (2.7x) | **3.9 ms** (143x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5290 ms | 4916 ms | 5290 ms | Gradle `--build-cache`: 4448 ms | — | **2.4 ms** (2168x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1495 ms | 232 ms | 1472 ms | `ccache`: 295 ms | **1466 ms** (1.00x) | **5.0 ms** (294x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 398 ms | 189 ms | 396 ms | `sccache`: n/a | **152 ms** (2.6x) | **5.0 ms** (79x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5480 ms | 5212 ms | 5480 ms | Gradle `--build-cache`: 4769 ms | — | **7.4 ms** (745x) |

Total archived runs in [`history.json`](history.json): **43**.
