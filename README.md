# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`42ae57e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,005** (21x) | **15,737** (18x) | **1,025** (1.8x) MB/s | 349 MB/s | 156.4 -> **24.3 us** (6.4x) | 104.6 -> **10.3 ms** (**10x**) | 1x | 22.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,297** (24x) | **7,916** (8.0x) | **740** (1.22x) MB/s | 322 MB/s | 175.3 -> **15.5 us** (11x) | 141.9 -> **14.4 ms** (**9.8x**) | 1x | 56.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,455** (21x) | **62,557** (17x) | **1,460** (2.0x) MB/s | 2,554 MB/s | 32.6 -> **4.4 us** (7.3x) | 11.3 -> **1.4 ms** (**8.1x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,419** (47x) | **12,715** (4.1x) | **871** (1.23x) MB/s | 2,408 MB/s | 50.2 -> **6.3 us** (8.0x) | 15.2 -> **1.8 ms** (**8.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,481** (21x) | **16,461** (6.3x) | **1,223** (1.8x) MB/s | 1,577 MB/s | 56.8 -> **13.8 us** (4.1x) | 30.0 -> **5.3 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,366** (18x) | **66,556** (19x) | **1,524** (1.9x) MB/s | 590 MB/s | 71.1 -> **22.9 us** (3.1x) | 395.2 -> **28.6 ms** (**14x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,366 MB/s**, SSE2 `find_byte` **66,556 MB/s**, statcache **71.1 -> 22.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **395.2 ms** to **28.6 ms** (**13.8x faster**, saving **733.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 564 ms | 182 ms | 560 ms | `ccache`: 185 ms · `sccache`: 201 ms | **398 ms** (1.41x) | **3.7 ms** (153x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 222 ms | 82 ms | 217 ms | `sccache`: 207 ms | **146 ms** (1.49x) | **5.0 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5194 ms | 5262 ms | 5194 ms | Gradle `--build-cache`: 4889 ms | — | **4.3 ms** (1208x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 504 ms | 138 ms | 371 ms | `ccache`: 140 ms · `sccache`: 156 ms | **293 ms** (1.27x) | **4.2 ms** (88x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 108 ms | 239 ms | `sccache`: 206 ms | **165 ms** (1.45x) | **5.0 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5069 ms | 4840 ms | 5069 ms | Gradle `--build-cache`: 4528 ms | — | **4.9 ms** (1041x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 95 ms | 348 ms | `ccache`: 110 ms · `sccache`: 116 ms | **108 ms** (3.2x) | **0.8 ms** (440x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 145 ms | 52 ms | 143 ms | `sccache`: 127 ms | **81 ms** (1.8x) | **1.7 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3904 ms | 3739 ms | 3904 ms | Gradle `--build-cache`: 3832 ms | — | **0.8 ms** (4647x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 355 ms | 132 ms | 359 ms | `ccache`: 128 ms · `sccache`: 144 ms | **137 ms** (2.6x) | **1.1 ms** (330x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 217 ms | 99 ms | 224 ms | `sccache`: 195 ms | **127 ms** (1.8x) | **1.8 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4665 ms | 4529 ms | 4665 ms | Gradle `--build-cache`: 4185 ms | — | **1.2 ms** (3987x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 639 ms | 185 ms | 785 ms | `ccache`: 225 ms · `sccache`: 234 ms | **279 ms** (2.8x) | **2.1 ms** (369x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 408 ms | 184 ms | 385 ms | `sccache`: 460 ms | **259 ms** (1.49x) | **3.5 ms** (111x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4010 ms | 3881 ms | 4010 ms | Gradle `--build-cache`: 3581 ms | — | **3.2 ms** (1241x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1438 ms | 198 ms | 1416 ms | `ccache`: 304 ms · `sccache`: 1028 ms | **316 ms** (4.5x) | **6.8 ms** (208x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 380 ms | 177 ms | 368 ms | `sccache`: 526 ms | **278 ms** (1.33x) | **5.3 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6395 ms | 6016 ms | 6395 ms | Gradle `--build-cache`: 5408 ms | — | **8.8 ms** (731x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **113**.
