# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`3840e05`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,591** (26x) | **23,090** (19x) | **1,318** (1.9x) MB/s | 495 MB/s | 62.2 -> **8.0 us** (7.7x) | 55.5 -> **4.5 ms** (**12x**) | 1x | 16.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,445** (24x) | **7,423** (7.5x) | **734** (1.24x) MB/s | 297 MB/s | 98.0 -> **16.8 us** (5.8x) | 144.8 -> **11.2 ms** (**13x**) | 1x | 47.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,421** (21x) | **61,621** (17x) | **1,423** (2.0x) MB/s | 2,655 MB/s | 34.3 -> **4.7 us** (7.3x) | 10.5 -> **1.3 ms** (**8.1x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,150** (48x) | **12,571** (4.0x) | **876** (1.24x) MB/s | 2,174 MB/s | 51.0 -> **8.3 us** (6.2x) | 19.1 -> **2.0 ms** (**9.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **8,059** (21x) | **17,831** (6.0x) | **1,314** (1.6x) MB/s | 1,964 MB/s | 59.2 -> **12.2 us** (4.8x) | 25.0 -> **4.2 ms** (**6.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,028** (21x) | **44,843** (26x) | **1,370** (1.9x) MB/s | 578 MB/s | 74.2 -> **23.4 us** (3.2x) | 406.6 -> **26.9 ms** (**15x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,028 MB/s**, SSE2 `find_byte` **44,843 MB/s**, statcache **74.2 -> 23.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **406.6 ms** to **26.9 ms** (**15.1x faster**, saving **759.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 526 ms | 99 ms | 344 ms | `ccache`: 101 ms · `sccache`: 112 ms | **118 ms** (2.9x) | **2.4 ms** (141x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 145 ms | 51 ms | 139 ms | `sccache`: 117 ms | **85 ms** (1.6x) | **3.4 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3903 ms | 3934 ms | 3903 ms | Gradle `--build-cache`: 3681 ms | — | **2.3 ms** (1720x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 382 ms | 140 ms | 380 ms | `ccache`: 139 ms · `sccache`: 154 ms | **172 ms** (2.2x) | **4.2 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 105 ms | 239 ms | `sccache`: 214 ms | **165 ms** (1.45x) | **4.4 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5011 ms | 4962 ms | 5011 ms | Gradle `--build-cache`: 4473 ms | — | **4.9 ms** (1031x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 105 ms | 347 ms | `ccache`: 107 ms · `sccache`: 119 ms | **100 ms** (3.5x) | **0.8 ms** (418x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 54 ms | 145 ms | `sccache`: 134 ms | **78 ms** (1.9x) | **1.6 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4176 ms | 4104 ms | 4176 ms | Gradle `--build-cache`: 3825 ms | — | **0.8 ms** (5093x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 380 ms | 141 ms | 390 ms | `ccache`: 139 ms · `sccache`: 155 ms | **131 ms** (3.0x) | **1.2 ms** (320x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 242 ms | 108 ms | 235 ms | `sccache`: 215 ms | **138 ms** (1.7x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5030 ms | 4917 ms | 5030 ms | Gradle `--build-cache`: 4685 ms | — | **1.1 ms** (4412x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 530 ms | 138 ms | 588 ms | `ccache`: 260 ms · `sccache`: 185 ms | **165 ms** (3.6x) | **1.9 ms** (308x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 389 ms | 148 ms | 377 ms | `sccache`: 463 ms | **285 ms** (1.32x) | **2.4 ms** (161x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3152 ms | 3287 ms | 3152 ms | Gradle `--build-cache`: 2862 ms | — | **3.2 ms** (970x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1850 ms | 456 ms | 1678 ms | `ccache`: 658 ms · `sccache`: 1444 ms | **283 ms** (5.9x) | **6.7 ms** (251x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 432 ms | 339 ms | 598 ms | `sccache`: 623 ms | **453 ms** (1.32x) | **6.7 ms** (90x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 18032 ms | 6419 ms | 18032 ms | Gradle `--build-cache`: 5955 ms | — | **10.8 ms** (1670x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **146**.
