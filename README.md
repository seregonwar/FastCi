# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`31c087f`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,989** (21x) | **19,487** (17x) | **1,324** (1.8x) MB/s | 438 MB/s | 92.0 -> **17.3 us** (5.3x) | 91.9 -> **7.5 ms** (**12x**) | 1x | 19.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,351** (24x) | **8,031** (8.3x) | **739** (1.27x) MB/s | 309 MB/s | 100.5 -> **17.8 us** (5.6x) | 132.6 -> **13.4 ms** (**9.9x**) | 1x | 68.6 MiB |
| **Linux x64 (GCC)** | ASM | **7,929** (21x) | **40,096** (14x) | **1,280** (2.2x) MB/s | 1,810 MB/s | 48.6 -> **9.5 us** (5.1x) | 19.5 -> **2.8 ms** (**6.9x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,602** (52x) | **16,615** (5.5x) | **1,011** (1.25x) MB/s | 2,925 MB/s | 43.2 -> **6.3 us** (6.8x) | 10.8 -> **1.2 ms** (**8.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,362** (18x) | **14,371** (8.1x) | **1,106** (1.7x) MB/s | 712 MB/s | 59.1 -> **13.4 us** (4.4x) | 38.9 -> **7.0 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,375** (19x) | **39,880** (14x) | **1,073** (1.9x) MB/s | 473 MB/s | 88.0 -> **22.9 us** (3.8x) | 395.2 -> **34.9 ms** (**11x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 23.7x -> 17.7x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,375 MB/s**, SSE2 `find_byte` **39,880 MB/s**, statcache **88.0 -> 22.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **395.2 ms** to **34.9 ms** (**11.3x faster**, saving **720.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 529 ms | 145 ms | 442 ms | `ccache`: 142 ms · `sccache`: 160 ms | **157 ms** (2.8x) | **4.2 ms** (105x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 179 ms | 68 ms | 177 ms | `sccache`: 166 ms | **71 ms** (2.5x) | **4.8 ms** (37x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4260 ms | 4348 ms | 4260 ms | Gradle `--build-cache`: 4012 ms | — | **3.8 ms** (1136x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 613 ms | 140 ms | 372 ms | `ccache`: 134 ms · `sccache`: 153 ms | **160 ms** (2.3x) | **4.8 ms** (77x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 104 ms | 231 ms | `sccache`: 212 ms | **80 ms** (2.9x) | **7.1 ms** (32x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4993 ms | 4808 ms | 4993 ms | Gradle `--build-cache`: 4627 ms | — | **4.2 ms** (1178x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 559 ms | 167 ms | 552 ms | `ccache`: 166 ms · `sccache`: 184 ms | **133 ms** (4.1x) | **1.5 ms** (359x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 202 ms | 76 ms | 199 ms | `sccache`: 185 ms | **56 ms** (3.6x) | **2.3 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5591 ms | 5550 ms | 5591 ms | Gradle `--build-cache`: 5299 ms | — | **1.7 ms** (3213x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 280 ms | 116 ms | 251 ms | `ccache`: 88 ms · `sccache`: 100 ms | **68 ms** (3.7x) | **0.8 ms** (295x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 173 ms | 78 ms | 169 ms | `sccache`: 158 ms | **37 ms** (4.6x) | **1.4 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2988 ms | 2941 ms | 2988 ms | Gradle `--build-cache`: 2728 ms | — | **0.9 ms** (3213x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 797 ms | 192 ms | 660 ms | `ccache`: 280 ms · `sccache`: 278 ms | **181 ms** (3.7x) | **2.1 ms** (313x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 414 ms | 175 ms | 429 ms | `sccache`: 568 ms | **179 ms** (2.4x) | **3.5 ms** (123x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5893 ms | 4794 ms | 5893 ms | Gradle `--build-cache`: 3913 ms | — | **2.9 ms** (2068x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1966 ms | 251 ms | 1941 ms | `ccache`: 327 ms · `sccache`: 881 ms | **269 ms** (7.2x) | **4.2 ms** (457x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 491 ms | 216 ms | 482 ms | `sccache`: 626 ms | **200 ms** (2.4x) | **3.8 ms** (128x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7957 ms | 7663 ms | 7957 ms | Gradle `--build-cache`: 7156 ms | — | **5.2 ms** (1536x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **222**.
