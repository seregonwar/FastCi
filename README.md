# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`230f345`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **11,024** (21x) | **33,941** (16x) | **1,400** (2.9x) MB/s | 685 MB/s | 84.0 -> **1.8 us** (46x) | 88.9 -> **6.1 ms** (**15x**) | 1x | 25.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,275** (24x) | **8,101** (8.1x) | **738** (1.22x) MB/s | 318 MB/s | 166.3 -> **1.5 us** (108x) | 591.1 -> **13.1 ms** (**45x**) | 1x | 52.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,412** (21x) | **64,166** (17x) | **1,477** (2.0x) MB/s | 2,757 MB/s | 28.5 -> **0.4 us** (69x) | 16.5 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,615** (47x) | **12,572** (4.3x) | **881** (1.24x) MB/s | 2,424 MB/s | 44.3 -> **0.7 us** (66x) | 19.9 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,958** (23x) | **19,449** (6.2x) | **1,367** (1.7x) MB/s | 1,996 MB/s | 39.4 -> **0.9 us** (46x) | 18.6 -> **4.3 ms** (**4.3x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,180** (21x) | **61,951** (15x) | **1,491** (3.2x) MB/s | 774 MB/s | 50.9 -> **2.7 us** (19x) | 452.0 -> **24.2 ms** (**19x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,180 MB/s**, SSE2 `find_byte` **61,951 MB/s**, statcache **50.9 -> 2.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **452.0 ms** to **24.2 ms** (**18.7x faster**, saving **855.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 638 ms | 132 ms | 390 ms | `ccache`: 130 ms | **144 ms** (2.7x) | **2.1 ms** (187x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 156 ms | 61 ms | 159 ms | `sccache`: n/a | **66 ms** (2.4x) | **3.2 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3360 ms | 3320 ms | 3360 ms | Gradle `--build-cache`: 3099 ms | — | **2.4 ms** (1430x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 405 ms | 147 ms | 398 ms | `ccache`: 142 ms | **179 ms** (2.2x) | **3.7 ms** (107x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 243 ms | 111 ms | 251 ms | `sccache`: n/a | **78 ms** (3.2x) | **4.7 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5322 ms | 5211 ms | 5322 ms | Gradle `--build-cache`: 4728 ms | — | **3.8 ms** (1390x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 368 ms | 113 ms | 373 ms | `ccache`: 112 ms | **103 ms** (3.6x) | **0.7 ms** (557x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 164 ms | 59 ms | 163 ms | `sccache`: n/a | **51 ms** (3.2x) | **1.6 ms** (99x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3997 ms | 4235 ms | 3997 ms | Gradle `--build-cache`: 3668 ms | — | **0.7 ms** (5475x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 139 ms | 375 ms | `ccache`: 132 ms | **129 ms** (2.9x) | **0.9 ms** (416x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 224 ms | 100 ms | 222 ms | `sccache`: 198 ms | **148 ms** (1.50x) | **1.9 ms** (115x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4825 ms | 4756 ms | 4825 ms | Gradle `--build-cache`: 4380 ms | — | **1.1 ms** (4595x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 332 ms | 116 ms | 341 ms | `ccache`: 161 ms | **128 ms** (2.7x) | **1.1 ms** (318x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 354 ms | 120 ms | 297 ms | `sccache`: 354 ms | **174 ms** (1.7x) | **2.0 ms** (152x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2960 ms | 3037 ms | 2960 ms | Gradle `--build-cache`: 2758 ms | — | **2.1 ms** (1430x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1303 ms | 209 ms | 1306 ms | `ccache`: 315 ms | **1320 ms** (0.99x) | **4.2 ms** (312x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 407 ms | 187 ms | 366 ms | `sccache`: n/a | **140 ms** (2.6x) | **4.4 ms** (83x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4748 ms | 4496 ms | 4748 ms | Gradle `--build-cache`: 4165 ms | — | **6.9 ms** (687x) |

Total archived runs in [`history.json`](history.json): **32**.
