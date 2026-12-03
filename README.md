# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e7604b5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,620** (26x) | **23,193** (19x) | **1,314** (1.9x) MB/s | 537 MB/s | 94.2 -> **9.9 us** (9.5x) | 63.0 -> **5.6 ms** (**11x**) | 1x | 22.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,341** (24x) | **7,381** (7.5x) | **734** (1.24x) MB/s | 298 MB/s | 178.5 -> **15.5 us** (11x) | 157.6 -> **14.8 ms** (**11x**) | 1x | 60.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,576** (21x) | **64,220** (17x) | **1,478** (2.0x) MB/s | 2,836 MB/s | 32.3 -> **4.3 us** (7.5x) | 10.6 -> **1.4 ms** (**7.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,982** (48x) | **12,542** (4.3x) | **878** (1.25x) MB/s | 2,371 MB/s | 51.6 -> **6.2 us** (8.3x) | 20.6 -> **2.1 ms** (**9.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,034** (20x) | **5,613** (4.5x) | **489** (0.79x) MB/s | 714 MB/s | 60.1 -> **38.7 us** (1.6x) | 58.1 -> **8.7 ms** (**6.7x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,051** (21x) | **33,613** (25x) | **1,126** (2.0x) MB/s | 467 MB/s | 113.1 -> **40.8 us** (2.8x) | 580.7 -> **40.5 ms** (**14x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.6ms -> 8.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,051 MB/s**, SSE2 `find_byte` **33,613 MB/s**, statcache **113.1 -> 40.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **580.7 ms** to **40.5 ms** (**14.3x faster**, saving **1080.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 554 ms | 92 ms | 346 ms | `ccache`: 95 ms · `sccache`: 107 ms | **224 ms** (1.5x) | **2.2 ms** (159x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 49 ms | 137 ms | `sccache`: 116 ms | **90 ms** (1.5x) | **3.5 ms** (39x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4015 ms | 3693 ms | 4015 ms | Gradle `--build-cache`: 3616 ms | — | **2.1 ms** (1876x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 402 ms | 146 ms | 389 ms | `ccache`: 141 ms · `sccache`: 167 ms | **317 ms** (1.23x) | **4.5 ms** (87x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 255 ms | 113 ms | 249 ms | `sccache`: 225 ms | **185 ms** (1.35x) | **5.3 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5455 ms | 5185 ms | 5455 ms | Gradle `--build-cache`: 4885 ms | — | **5.1 ms** (1072x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 342 ms | 95 ms | 353 ms | `ccache`: 101 ms · `sccache`: 109 ms | **101 ms** (3.5x) | **0.7 ms** (484x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 141 ms | 48 ms | 135 ms | `sccache`: 115 ms | **71 ms** (1.9x) | **1.6 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3923 ms | 3974 ms | 3923 ms | Gradle `--build-cache`: 3569 ms | — | **0.8 ms** (4670x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 396 ms | 139 ms | 377 ms | `ccache`: 135 ms · `sccache`: 142 ms | **133 ms** (2.8x) | **1.1 ms** (356x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 216 ms | 98 ms | 213 ms | `sccache`: 194 ms | **133 ms** (1.6x) | **1.8 ms** (119x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4731 ms | 4793 ms | 4731 ms | Gradle `--build-cache`: 4478 ms | — | **1.2 ms** (3816x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 942 ms | 219 ms | 899 ms | `ccache`: 349 ms · `sccache`: 313 ms | **387 ms** (2.3x) | **2.0 ms** (445x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 506 ms | 190 ms | 494 ms | `sccache`: 465 ms | **320 ms** (1.5x) | **3.2 ms** (153x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5922 ms | 5380 ms | 5922 ms | Gradle `--build-cache`: 5467 ms | — | **4.8 ms** (1234x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2066 ms | 275 ms | 2105 ms | `ccache`: 388 ms · `sccache`: 1428 ms | **468 ms** (4.5x) | **9.7 ms** (217x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 539 ms | 243 ms | 522 ms | `sccache`: 771 ms | **411 ms** (1.27x) | **8.9 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7584 ms | 7588 ms | 7584 ms | Gradle `--build-cache`: 7097 ms | — | **14.7 ms** (515x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **119**.
