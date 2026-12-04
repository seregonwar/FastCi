# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c5c7367`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,575** (26x) | **15,878** (16x) | **1,043** (1.8x) MB/s | 371 MB/s | 164.2 -> **13.3 us** (12x) | 99.0 -> **8.9 ms** (**11x**) | 1x | 27.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,500** (25x) | **8,003** (8.0x) | **738** (1.23x) MB/s | 316 MB/s | 168.9 -> **10.5 us** (16x) | 131.8 -> **14.4 ms** (**9.1x**) | 1x | 52.9 MiB |
| **Linux x64 (GCC)** | ASM | **8,847** (20x) | **44,882** (13x) | **1,526** (2.1x) MB/s | 2,224 MB/s | 39.9 -> **7.3 us** (5.5x) | 15.9 -> **2.4 ms** (**6.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,568** (52x) | **16,806** (5.6x) | **1,010** (1.25x) MB/s | 3,102 MB/s | 39.1 -> **2.8 us** (14x) | 9.4 -> **1.2 ms** (**8.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,366** (27x) | **16,371** (6.2x) | **577** (1.01x) MB/s | 381 MB/s | 125.1 -> **10.8 us** (12x) | 49.4 -> **8.4 ms** (**5.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,081** (21x) | **54,895** (16x) | **1,193** (3.1x) MB/s | 673 MB/s | 73.6 -> **17.1 us** (4.3x) | 458.5 -> **22.3 ms** (**21x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,081 MB/s**, SSE2 `find_byte` **54,895 MB/s**, statcache **73.6 -> 17.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **458.5 ms** to **22.3 ms** (**20.6x faster**, saving **872.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 685 ms | 136 ms | 485 ms | `ccache`: 142 ms · `sccache`: 156 ms | **166 ms** (2.9x) | **2.8 ms** (171x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 196 ms | 70 ms | 193 ms | `sccache`: 176 ms | **127 ms** (1.5x) | **4.7 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4787 ms | 4807 ms | 4787 ms | Gradle `--build-cache`: 4460 ms | — | **3.0 ms** (1606x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 349 ms | 127 ms | 345 ms | `ccache`: 124 ms · `sccache`: 141 ms | **158 ms** (2.2x) | **4.4 ms** (79x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 216 ms | 97 ms | 216 ms | `sccache`: 185 ms | **157 ms** (1.38x) | **4.6 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4544 ms | 4436 ms | 4544 ms | Gradle `--build-cache`: 4177 ms | — | **4.7 ms** (967x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 549 ms | 182 ms | 453 ms | `ccache`: 150 ms · `sccache`: 170 ms | **147 ms** (3.1x) | **1.2 ms** (381x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 185 ms | 70 ms | 186 ms | `sccache`: 176 ms | **103 ms** (1.8x) | **2.1 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4638 ms | 4580 ms | 4638 ms | Gradle `--build-cache`: 4341 ms | — | **1.5 ms** (3113x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 231 ms | 76 ms | 232 ms | `ccache`: 73 ms · `sccache`: 84 ms | **68 ms** (3.4x) | **0.8 ms** (310x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 141 ms | 64 ms | 137 ms | `sccache`: 121 ms | **83 ms** (1.7x) | **1.3 ms** (109x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2521 ms | 2448 ms | 2521 ms | Gradle `--build-cache`: 2227 ms | — | **0.8 ms** (3152x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1104 ms | 230 ms | 919 ms | `ccache`: 460 ms · `sccache`: 343 ms | **340 ms** (2.7x) | **1.9 ms** (471x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 580 ms | 179 ms | 528 ms | `sccache`: 521 ms | **316 ms** (1.7x) | **4.1 ms** (129x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6935 ms | 6706 ms | 6935 ms | Gradle `--build-cache`: 5228 ms | — | **5.4 ms** (1275x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1490 ms | 214 ms | 1556 ms | `ccache`: 319 ms · `sccache`: 1052 ms | **261 ms** (6.0x) | **5.4 ms** (289x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 392 ms | 187 ms | 396 ms | `sccache`: 554 ms | **280 ms** (1.41x) | **4.9 ms** (81x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5910 ms | 5639 ms | 5910 ms | Gradle `--build-cache`: 4960 ms | — | **8.9 ms** (664x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **129**.
