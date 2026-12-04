# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`64d012a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,535** (26x) | **23,424** (19x) | **1,288** (1.8x) MB/s | 488 MB/s | 68.6 -> **8.7 us** (7.9x) | 59.1 -> **4.8 ms** (**12x**) | 1x | 17.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,474** (39x) | **12,171** (8.3x) | **937** (1.18x) MB/s | 436 MB/s | 76.2 -> **12.8 us** (6.0x) | 182.5 -> **7.2 ms** (**26x**) | 1x | 55.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,686** (21x) | **64,222** (17x) | **1,488** (2.0x) MB/s | 3,000 MB/s | 32.5 -> **4.7 us** (6.9x) | 9.9 -> **1.3 ms** (**7.7x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,531** (47x) | **12,630** (4.0x) | **878** (1.24x) MB/s | 2,512 MB/s | 51.6 -> **8.2 us** (6.3x) | 15.3 -> **2.0 ms** (**7.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,390** (28x) | **15,094** (6.4x) | **674** (1.35x) MB/s | 384 MB/s | 62.0 -> **34.2 us** (1.8x) | 47.1 -> **8.1 ms** (**5.8x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,184** (21x) | **44,199** (26x) | **1,465** (2.0x) MB/s | 610 MB/s | 72.8 -> **21.9 us** (3.3x) | 486.7 -> **32.9 ms** (**15x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,184 MB/s**, SSE2 `find_byte` **44,199 MB/s**, statcache **72.8 -> 21.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **486.7 ms** to **32.9 ms** (**14.8x faster**, saving **907.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 729 ms | 109 ms | 363 ms | `ccache`: 108 ms · `sccache`: 122 ms | **126 ms** (2.9x) | **2.2 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 158 ms | 56 ms | 158 ms | `sccache`: 138 ms | **97 ms** (1.6x) | **3.5 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4381 ms | 4097 ms | 4381 ms | Gradle `--build-cache`: 3461 ms | — | **2.5 ms** (1788x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 269 ms | 81 ms | 240 ms | `ccache`: 79 ms · `sccache`: 88 ms | **99 ms** (2.4x) | **2.6 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 155 ms | 71 ms | 152 ms | `sccache`: 128 ms | **106 ms** (1.43x) | **3.3 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2548 ms | 2483 ms | 2548 ms | Gradle `--build-cache`: 2253 ms | — | **2.4 ms** (1066x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 336 ms | 88 ms | 330 ms | `ccache`: 88 ms · `sccache`: 102 ms | **89 ms** (3.7x) | **0.8 ms** (408x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 138 ms | 46 ms | 127 ms | `sccache`: 110 ms | **66 ms** (1.9x) | **1.5 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4065 ms | 3946 ms | 4065 ms | Gradle `--build-cache`: 3429 ms | — | **0.8 ms** (5212x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 347 ms | 137 ms | 354 ms | `ccache`: 135 ms · `sccache`: 147 ms | **125 ms** (2.8x) | **1.1 ms** (310x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 217 ms | 100 ms | 220 ms | `sccache`: 196 ms | **128 ms** (1.7x) | **1.8 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4739 ms | 4629 ms | 4739 ms | Gradle `--build-cache`: 4347 ms | — | **1.1 ms** (4157x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 904 ms | 197 ms | 766 ms | `ccache`: 343 ms · `sccache`: 354 ms | **239 ms** (3.2x) | **2.6 ms** (291x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 944 ms | 295 ms | 641 ms | `sccache`: 673 ms | **398 ms** (1.6x) | **4.3 ms** (148x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5433 ms | 8394 ms | 5433 ms | Gradle `--build-cache`: 6043 ms | — | **7.2 ms** (750x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1668 ms | 237 ms | 1662 ms | `ccache`: 657 ms · `sccache`: 1133 ms | **290 ms** (5.7x) | **6.5 ms** (256x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 506 ms | 327 ms | 511 ms | `sccache`: 595 ms | **310 ms** (1.6x) | **6.4 ms** (79x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6416 ms | 6171 ms | 6416 ms | Gradle `--build-cache`: 5722 ms | — | **10.7 ms** (602x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **150**.
