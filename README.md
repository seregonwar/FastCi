# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`432ce62`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,615** (26x) | **23,485** (19x) | **1,317** (1.9x) MB/s | 489 MB/s | 94.1 -> **9.7 us** (9.7x) | 60.2 -> **6.4 ms** (**9.5x**) | 1x | 24.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,708** (25x) | **7,945** (8.1x) | **739** (1.20x) MB/s | 312 MB/s | 173.2 -> **15.2 us** (11x) | 131.4 -> **11.3 ms** (**12x**) | 1x | 56.0 MiB |
| **Linux x64 (GCC)** | ASM | **8,877** (20x) | **46,528** (13x) | **1,536** (2.1x) MB/s | 2,262 MB/s | 42.1 -> **10.9 us** (3.9x) | 16.2 -> **2.3 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,657** (49x) | **12,642** (4.3x) | **881** (1.24x) MB/s | 2,586 MB/s | 49.0 -> **5.9 us** (8.3x) | 15.3 -> **1.8 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,273** (22x) | **17,291** (6.4x) | **1,135** (1.6x) MB/s | 1,164 MB/s | 58.6 -> **12.9 us** (4.5x) | 33.4 -> **5.3 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,077** (21x) | **46,584** (27x) | **1,466** (2.0x) MB/s | 601 MB/s | 88.7 -> **32.6 us** (2.7x) | 558.9 -> **46.0 ms** (**12x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,077 MB/s**, SSE2 `find_byte` **46,584 MB/s**, statcache **88.7 -> 32.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **558.9 ms** to **46.0 ms** (**12.1x faster**, saving **1025.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 582 ms | 94 ms | 339 ms | `ccache`: 96 ms · `sccache`: 113 ms | **226 ms** (1.5x) | **2.5 ms** (135x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 49 ms | 134 ms | `sccache`: 112 ms | **82 ms** (1.6x) | **3.4 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3755 ms | 3603 ms | 3755 ms | Gradle `--build-cache`: 3589 ms | — | **2.1 ms** (1788x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 372 ms | 137 ms | 362 ms | `ccache`: 132 ms · `sccache`: 147 ms | **285 ms** (1.27x) | **4.2 ms** (86x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 223 ms | 102 ms | 225 ms | `sccache`: 198 ms | **162 ms** (1.39x) | **4.9 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4796 ms | 4590 ms | 4796 ms | Gradle `--build-cache`: 4299 ms | — | **5.1 ms** (942x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 447 ms | 146 ms | 439 ms | `ccache`: 146 ms · `sccache`: 168 ms | **169 ms** (2.6x) | **1.3 ms** (340x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 185 ms | 70 ms | 188 ms | `sccache`: 175 ms | **106 ms** (1.8x) | **2.1 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4786 ms | 4696 ms | 4786 ms | Gradle `--build-cache`: 4393 ms | — | **1.5 ms** (3234x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 126 ms | 352 ms | `ccache`: 128 ms · `sccache`: 141 ms | **129 ms** (2.7x) | **1.1 ms** (335x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 208 ms | 98 ms | 215 ms | `sccache`: 182 ms | **120 ms** (1.8x) | **1.7 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4526 ms | 4415 ms | 4526 ms | Gradle `--build-cache`: 4133 ms | — | **1.2 ms** (3836x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 608 ms | 168 ms | 776 ms | `ccache`: 356 ms · `sccache`: 234 ms | **283 ms** (2.7x) | **2.4 ms** (330x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 406 ms | 154 ms | 384 ms | `sccache`: 531 ms | **288 ms** (1.33x) | **3.4 ms** (114x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4913 ms | 6742 ms | 4913 ms | Gradle `--build-cache`: 4348 ms | — | **4.1 ms** (1198x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1634 ms | 278 ms | 1645 ms | `ccache`: 340 ms · `sccache`: 1133 ms | **432 ms** (3.8x) | **7.8 ms** (211x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 451 ms | 199 ms | 432 ms | `sccache`: 624 ms | **344 ms** (1.26x) | **6.8 ms** (64x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6223 ms | 5948 ms | 6223 ms | Gradle `--build-cache`: 5586 ms | — | **11.6 ms** (536x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **121**.
