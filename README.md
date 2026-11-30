# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a21d310`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,456** (26x) | **23,003** (19x) | **1,299** (1.8x) MB/s | 487 MB/s | 135.4 -> **0.9 us** (149x) | 88.7 -> **7.5 ms** (**12x**) | 1x | 21.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,410** (24x) | **7,940** (7.9x) | **736** (1.18x) MB/s | 272 MB/s | 161.7 -> **2.3 us** (70x) | 166.8 -> **11.9 ms** (**14x**) | 1x | 49.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,433** (21x) | **64,089** (17x) | **1,464** (2.0x) MB/s | 2,561 MB/s | 29.1 -> **0.4 us** (70x) | 16.4 -> **1.5 ms** (**11x**) | 1x | 13.7 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,771** (45x) | **12,536** (4.2x) | **877** (1.24x) MB/s | 2,343 MB/s | 44.6 -> **0.7 us** (66x) | 24.7 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,878** (21x) | **14,888** (7.1x) | **764** (1.22x) MB/s | 1,124 MB/s | 48.6 -> **1.0 us** (46x) | 89.1 -> **5.6 ms** (**16x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,025** (21x) | **36,889** (12x) | **1,224** (2.1x) MB/s | 485 MB/s | 74.3 -> **4.6 us** (16x) | 496.7 -> **35.1 ms** (**14x**) | 2x | 5.4 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,025 MB/s**, SSE2 `find_byte` **36,889 MB/s**, statcache **74.3 -> 4.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **496.7 ms** to **35.1 ms** (**14.1x faster**, saving **923.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 556 ms | 104 ms | 406 ms | `ccache`: 106 ms | **118 ms** (3.4x) | **1.8 ms** (228x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 53 ms | 147 ms | `sccache`: n/a | **63 ms** (2.3x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4111 ms | 4086 ms | 4111 ms | Gradle `--build-cache`: 3936 ms | — | **2.3 ms** (1811x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 432 ms | 144 ms | 383 ms | `ccache`: 139 ms | **172 ms** (2.2x) | **3.8 ms** (102x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 106 ms | 288 ms | `sccache`: n/a | **79 ms** (3.6x) | **4.7 ms** (61x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5089 ms | 5026 ms | 5089 ms | Gradle `--build-cache`: 4614 ms | — | **3.6 ms** (1406x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 115 ms | 368 ms | `ccache`: 114 ms | **104 ms** (3.5x) | **0.7 ms** (519x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 155 ms | 57 ms | 154 ms | `sccache`: 138 ms | **50 ms** (3.1x) | **1.6 ms** (94x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4005 ms | 4215 ms | 4005 ms | Gradle `--build-cache`: 3707 ms | — | **0.8 ms** (5201x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 405 ms | 149 ms | 390 ms | `ccache`: 139 ms | **131 ms** (3.0x) | **1.0 ms** (394x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 243 ms | 107 ms | 247 ms | `sccache`: 208 ms | **57 ms** (4.3x) | **1.9 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5293 ms | 5046 ms | 5293 ms | Gradle `--build-cache`: 4649 ms | — | **1.1 ms** (4856x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 954 ms | 230 ms | 946 ms | `ccache`: 314 ms | **227 ms** (4.2x) | **1.4 ms** (662x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 532 ms | 200 ms | 570 ms | `sccache`: 459 ms | **212 ms** (2.7x) | **2.5 ms** (229x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4792 ms | 5095 ms | 4792 ms | Gradle `--build-cache`: 7013 ms | — | **7.4 ms** (644x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2271 ms | 300 ms | 2258 ms | `ccache`: 480 ms | **2324 ms** (0.97x) | **8.0 ms** (281x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 506 ms | 266 ms | 510 ms | `sccache`: n/a | **201 ms** (2.5x) | **9.0 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8205 ms | 8151 ms | 8205 ms | Gradle `--build-cache`: 7395 ms | — | **14.4 ms** (569x) |

Total archived runs in [`history.json`](history.json): **23**.
