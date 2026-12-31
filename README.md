# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`3bf1284`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,542** (26x) | **23,427** (19x) | **1,308** (1.8x) MB/s | 518 MB/s | 70.7 -> **8.3 us** (8.5x) | 57.3 -> **4.7 ms** (**12x**) | 1x | 17.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,305** (38x) | **12,160** (8.3x) | **938** (1.18x) MB/s | 431 MB/s | 78.6 -> **13.7 us** (5.7x) | 110.2 -> **8.3 ms** (**13x**) | 1x | 55.7 MiB |
| **Linux x64 (GCC)** | ASM | **10,653** (20x) | **68,056** (16x) | **1,523** (3.2x) MB/s | 2,640 MB/s | 42.8 -> **7.6 us** (5.6x) | 14.0 -> **1.9 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,086** (48x) | **12,529** (4.0x) | **879** (1.24x) MB/s | 2,479 MB/s | 53.0 -> **8.2 us** (6.5x) | 14.8 -> **1.9 ms** (**8.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,726** (20x) | **16,043** (6.0x) | **1,043** (1.6x) MB/s | 1,589 MB/s | 58.5 -> **14.7 us** (4.0x) | 39.0 -> **6.7 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,871** (21x) | **22,573** (17x) | **1,193** (2.1x) MB/s | 398 MB/s | 118.9 -> **35.3 us** (3.4x) | 387.3 -> **53.2 ms** (**7.3x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 32.5ms -> 53.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,871 MB/s**, SSE2 `find_byte` **22,573 MB/s**, statcache **118.9 -> 35.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **387.3 ms** to **53.2 ms** (**7.3x faster**, saving **668.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 370 ms | 96 ms | 342 ms | `ccache`: 102 ms · `sccache`: 112 ms | **118 ms** (2.9x) | **2.1 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 143 ms | 49 ms | 134 ms | `sccache`: 115 ms | **50 ms** (2.7x) | **3.5 ms** (39x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3621 ms | 3889 ms | 3621 ms | Gradle `--build-cache`: 3305 ms | — | **2.3 ms** (1568x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 253 ms | 88 ms | 247 ms | `ccache`: 81 ms · `sccache`: 93 ms | **105 ms** (2.3x) | **2.7 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 152 ms | 71 ms | 155 ms | `sccache`: 140 ms | **53 ms** (2.9x) | **3.2 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2855 ms | 2741 ms | 2855 ms | Gradle `--build-cache`: 2538 ms | — | **3.2 ms** (889x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 135 ms | 358 ms | `ccache`: 126 ms · `sccache`: 142 ms | **119 ms** (3.0x) | **1.2 ms** (287x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 170 ms | 64 ms | 169 ms | `sccache`: 161 ms | **47 ms** (3.6x) | **1.7 ms** (97x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3873 ms | 3559 ms | 3873 ms | Gradle `--build-cache`: 3375 ms | — | **1.3 ms** (2934x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 384 ms | 133 ms | 352 ms | `ccache`: 127 ms · `sccache`: 145 ms | **123 ms** (2.9x) | **1.2 ms** (291x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 226 ms | 100 ms | 222 ms | `sccache`: 198 ms | **47 ms** (4.7x) | **1.6 ms** (135x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4661 ms | 4672 ms | 4661 ms | Gradle `--build-cache`: 4209 ms | — | **1.1 ms** (4125x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 595 ms | 122 ms | 586 ms | `ccache`: 252 ms · `sccache`: 197 ms | **171 ms** (3.4x) | **2.1 ms** (275x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 438 ms | 197 ms | 437 ms | `sccache`: 503 ms | **171 ms** (2.6x) | **3.1 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6401 ms | 6521 ms | 6401 ms | Gradle `--build-cache`: 5794 ms | — | **2.5 ms** (2540x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2474 ms | 281 ms | 2508 ms | `ccache`: 435 ms · `sccache`: 1096 ms | **396 ms** (6.3x) | **10.1 ms** (248x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 592 ms | 264 ms | 601 ms | `sccache`: 759 ms | **529 ms** (1.14x) | **12.4 ms** (49x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 9020 ms | 8771 ms | 9020 ms | Gradle `--build-cache`: 8215 ms | — | **16.9 ms** (535x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **200**.
