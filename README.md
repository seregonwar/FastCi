# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`4be1d0b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,435** (26x) | **15,216** (16x) | **1,004** (1.8x) MB/s | 381 MB/s | 97.5 -> **12.7 us** (7.7x) | 91.0 -> **7.3 ms** (**13x**) | 1x | 18.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,243** (24x) | **7,755** (7.9x) | **731** (1.23x) MB/s | 286 MB/s | 105.0 -> **20.0 us** (5.2x) | 143.4 -> **13.5 ms** (**11x**) | 1x | 59.7 MiB |
| **Linux x64 (GCC)** | ASM | **7,909** (21x) | **38,822** (14x) | **1,270** (2.2x) MB/s | 1,886 MB/s | 46.9 -> **9.4 us** (5.0x) | 20.1 -> **2.8 ms** (**7.1x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,893** (48x) | **12,597** (4.2x) | **878** (1.25x) MB/s | 2,414 MB/s | 52.0 -> **8.2 us** (6.3x) | 14.0 -> **2.0 ms** (**7.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,283** (19x) | **13,498** (11x) | **1,167** (1.7x) MB/s | 642 MB/s | 58.7 -> **12.3 us** (4.8x) | 41.6 -> **7.4 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,424** (21x) | **61,193** (15x) | **1,409** (3.1x) MB/s | 693 MB/s | 68.2 -> **17.2 us** (4.0x) | 329.7 -> **22.2 ms** (**15x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,424 MB/s**, SSE2 `find_byte` **61,193 MB/s**, statcache **68.2 -> 17.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **329.7 ms** to **22.2 ms** (**14.9x faster**, saving **615.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 513 ms | 134 ms | 485 ms | `ccache`: 135 ms · `sccache`: 149 ms | **164 ms** (3.0x) | **4.3 ms** (114x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 186 ms | 66 ms | 192 ms | `sccache`: 165 ms | **71 ms** (2.7x) | **6.2 ms** (31x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5021 ms | 5079 ms | 5021 ms | Gradle `--build-cache`: 4799 ms | — | **3.7 ms** (1372x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 436 ms | 143 ms | 387 ms | `ccache`: 141 ms · `sccache`: 161 ms | **175 ms** (2.2x) | **4.5 ms** (85x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 246 ms | 108 ms | 244 ms | `sccache`: 215 ms | **81 ms** (3.0x) | **5.7 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5294 ms | 5252 ms | 5294 ms | Gradle `--build-cache`: 4779 ms | — | **4.3 ms** (1217x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 553 ms | 157 ms | 549 ms | `ccache`: 163 ms · `sccache`: 181 ms | **150 ms** (3.7x) | **1.5 ms** (371x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 199 ms | 75 ms | 199 ms | `sccache`: 183 ms | **54 ms** (3.7x) | **2.3 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5621 ms | 5417 ms | 5621 ms | Gradle `--build-cache`: 5011 ms | — | **1.8 ms** (3176x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 130 ms | 517 ms | `ccache`: 124 ms · `sccache`: 145 ms | **119 ms** (4.3x) | **1.2 ms** (438x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 220 ms | 100 ms | 222 ms | `sccache`: 192 ms | **45 ms** (4.9x) | **1.8 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4680 ms | 4585 ms | 4680 ms | Gradle `--build-cache`: 4329 ms | — | **1.2 ms** (4035x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 768 ms | 198 ms | 735 ms | `ccache`: 339 ms · `sccache`: 283 ms | **257 ms** (2.9x) | **4.5 ms** (165x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 485 ms | 202 ms | 413 ms | `sccache`: 491 ms | **163 ms** (2.5x) | **3.6 ms** (113x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6176 ms | 5330 ms | 6176 ms | Gradle `--build-cache`: 4841 ms | — | **3.0 ms** (2045x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1335 ms | 206 ms | 1306 ms | `ccache`: 254 ms · `sccache`: 711 ms | **237 ms** (5.5x) | **5.1 ms** (256x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 384 ms | 176 ms | 397 ms | `sccache`: 500 ms | **177 ms** (2.2x) | **5.2 ms** (76x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4936 ms | 5022 ms | 4936 ms | Gradle `--build-cache`: 5696 ms | — | **222.4 ms** (22x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **205**.
