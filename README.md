# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5d91ad9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,548** (26x) | **21,893** (18x) | **1,298** (1.8x) MB/s | 460 MB/s | 92.5 -> **0.9 us** (99x) | 79.3 -> **6.4 ms** (**12x**) | 1x | 24.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,496** (24x) | **7,549** (7.7x) | **740** (1.22x) MB/s | 317 MB/s | 147.5 -> **1.2 us** (120x) | 152.9 -> **11.5 ms** (**13x**) | 1x | 51.3 MiB |
| **Linux x64 (GCC)** | ASM | **8,909** (20x) | **46,762** (13x) | **1,535** (2.1x) MB/s | 2,272 MB/s | 33.8 -> **1.2 us** (29x) | 19.9 -> **2.3 ms** (**8.7x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,591** (47x) | **12,551** (4.3x) | **874** (1.23x) MB/s | 2,399 MB/s | 44.8 -> **0.7 us** (66x) | 23.9 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,353** (28x) | **16,667** (6.0x) | **704** (1.11x) MB/s | 695 MB/s | 53.4 -> **1.6 us** (33x) | 54.2 -> **8.3 ms** (**6.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,202** (21x) | **44,743** (13x) | **1,472** (2.0x) MB/s | 589 MB/s | 50.6 -> **3.2 us** (16x) | 351.2 -> **27.8 ms** (**13x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,202 MB/s**, SSE2 `find_byte` **44,743 MB/s**, statcache **50.6 -> 3.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **351.2 ms** to **27.8 ms** (**12.6x faster**, saving **646.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 525 ms | 108 ms | 357 ms | `ccache`: 119 ms | **219 ms** (1.6x) | **2.2 ms** (165x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 154 ms | 55 ms | 156 ms | `sccache`: n/a | **63 ms** (2.5x) | **3.4 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3954 ms | 4157 ms | 3954 ms | Gradle `--build-cache`: 3654 ms | — | **2.2 ms** (1773x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 357 ms | 129 ms | 343 ms | `ccache`: 122 ms | **248 ms** (1.38x) | **3.4 ms** (101x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 209 ms | 97 ms | 213 ms | `sccache`: n/a | **85 ms** (2.5x) | **4.4 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4510 ms | 4305 ms | 4510 ms | Gradle `--build-cache`: 4047 ms | — | **3.5 ms** (1307x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 446 ms | 146 ms | 445 ms | `ccache`: 149 ms | **159 ms** (2.8x) | **1.1 ms** (412x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 182 ms | 103 ms | 184 ms | `sccache`: 168 ms | **54 ms** (3.4x) | **2.1 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4688 ms | 4537 ms | 4688 ms | Gradle `--build-cache`: 4121 ms | — | **1.4 ms** (3422x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 141 ms | 382 ms | `ccache`: 140 ms | **394 ms** (0.97x) | **1.0 ms** (374x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 254 ms | 115 ms | 248 ms | `sccache`: 229 ms | **57 ms** (4.4x) | **1.9 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5553 ms | 5490 ms | 5553 ms | Gradle `--build-cache`: 5070 ms | — | **1.2 ms** (4628x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 857 ms | 236 ms | 893 ms | `ccache`: 357 ms | **343 ms** (2.6x) | **1.5 ms** (584x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 613 ms | 234 ms | 526 ms | `sccache`: 632 ms | **202 ms** (2.6x) | **3.0 ms** (176x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6692 ms | 6319 ms | 6692 ms | Gradle `--build-cache`: 5549 ms | — | **17.6 ms** (379x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1620 ms | 248 ms | 1614 ms | `ccache`: 471 ms | **1677 ms** (0.96x) | **6.1 ms** (263x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 498 ms | 181 ms | 390 ms | `sccache`: n/a | **149 ms** (2.6x) | **5.9 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5987 ms | 5794 ms | 5987 ms | Gradle `--build-cache`: 5497 ms | — | **9.7 ms** (615x) |

Total archived runs in [`history.json`](history.json): **45**.
