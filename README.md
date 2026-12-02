# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8b34eb9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,381** (26x) | **23,015** (19x) | **1,297** (1.8x) MB/s | 492 MB/s | 119.2 -> **12.7 us** (9.4x) | 83.0 -> **6.2 ms** (**13x**) | 1x | 23.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,360** (24x) | **8,032** (8.4x) | **721** (1.22x) MB/s | 285 MB/s | 175.0 -> **15.5 us** (11x) | 149.9 -> **11.7 ms** (**13x**) | 1x | 53.5 MiB |
| **Linux x64 (GCC)** | ASM | **10,056** (20x) | **62,585** (16x) | **1,355** (3.0x) MB/s | 2,518 MB/s | 43.9 -> **8.5 us** (5.2x) | 19.0 -> **2.1 ms** (**9.0x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,482** (47x) | **12,531** (4.0x) | **878** (1.24x) MB/s | 2,361 MB/s | 50.5 -> **5.9 us** (8.5x) | 20.6 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,195** (21x) | **14,371** (6.7x) | **1,137** (1.5x) MB/s | 1,861 MB/s | 64.3 -> **14.6 us** (4.4x) | 33.2 -> **4.5 ms** (**7.5x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,111** (21x) | **45,351** (13x) | **1,457** (2.0x) MB/s | 599 MB/s | 84.2 -> **32.7 us** (2.6x) | 547.4 -> **24.1 ms** (**23x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,111 MB/s**, SSE2 `find_byte` **45,351 MB/s**, statcache **84.2 -> 32.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **547.4 ms** to **24.1 ms** (**22.7x faster**, saving **1046.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 653 ms | 113 ms | 359 ms | `ccache`: 110 ms | **242 ms** (1.49x) | **2.5 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 159 ms | 58 ms | 159 ms | `sccache`: n/a | **93 ms** (1.7x) | **3.5 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4250 ms | 4015 ms | 4250 ms | Gradle `--build-cache`: 4025 ms | — | **2.5 ms** (1721x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 365 ms | 139 ms | 372 ms | `ccache`: 132 ms | **311 ms** (1.20x) | **4.1 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 222 ms | 100 ms | 509 ms | `sccache`: n/a | **127 ms** (4.0x) | **5.6 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4793 ms | 4571 ms | 4793 ms | Gradle `--build-cache`: 4384 ms | — | **3.8 ms** (1255x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 382 ms | 134 ms | 418 ms | `ccache`: 138 ms | **148 ms** (2.8x) | **1.2 ms** (354x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 175 ms | 65 ms | 185 ms | `sccache`: 172 ms | **82 ms** (2.2x) | **2.0 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4034 ms | 3864 ms | 4034 ms | Gradle `--build-cache`: 3437 ms | — | **1.4 ms** (2923x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 387 ms | 141 ms | 389 ms | `ccache`: 138 ms | **149 ms** (2.6x) | **1.1 ms** (341x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 102 ms | 228 ms | `sccache`: 215 ms | **117 ms** (2.0x) | **1.8 ms** (124x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4950 ms | 4951 ms | 4950 ms | Gradle `--build-cache`: 4491 ms | — | **1.2 ms** (4230x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 561 ms | 136 ms | 580 ms | `ccache`: 227 ms | **238 ms** (2.4x) | **1.8 ms** (315x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 347 ms | 138 ms | 347 ms | `sccache`: 380 ms | **361 ms** (0.96x) | **2.5 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3329 ms | 3164 ms | 3329 ms | Gradle `--build-cache`: 2888 ms | — | **2.6 ms** (1295x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1680 ms | 338 ms | 1682 ms | `ccache`: 478 ms | **1695 ms** (0.99x) | **7.5 ms** (223x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 409 ms | 183 ms | 404 ms | `sccache`: n/a | **254 ms** (1.6x) | **6.2 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6199 ms | 5950 ms | 6199 ms | Gradle `--build-cache`: 5675 ms | — | **11.8 ms** (524x) |

Total archived runs in [`history.json`](history.json): **67**.
