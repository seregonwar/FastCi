# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`78e0659`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,303** (25x) | **22,111** (18x) | **1,314** (1.8x) MB/s | 472 MB/s | 64.4 -> **9.7 us** (6.7x) | 58.7 -> **4.8 ms** (**12x**) | 1x | 18.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,457** (25x) | **8,048** (8.1x) | **739** (1.23x) MB/s | 292 MB/s | 98.4 -> **17.5 us** (5.6x) | 140.9 -> **12.1 ms** (**12x**) | 1x | 51.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,651** (21x) | **64,244** (18x) | **1,481** (2.0x) MB/s | 2,866 MB/s | 33.4 -> **5.0 us** (6.7x) | 10.3 -> **1.4 ms** (**7.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,726** (47x) | **12,596** (4.0x) | **874** (1.24x) MB/s | 2,289 MB/s | 51.9 -> **8.4 us** (6.1x) | 18.0 -> **2.0 ms** (**9.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,466** (21x) | **14,235** (5.8x) | **706** (1.17x) MB/s | 850 MB/s | 62.1 -> **14.0 us** (4.4x) | 39.0 -> **5.6 ms** (**6.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,944** (21x) | **38,326** (14x) | **1,224** (2.1x) MB/s | 465 MB/s | 110.4 -> **35.1 us** (3.1x) | 414.3 -> **44.3 ms** (**9.3x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 26.9x -> 21.1x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 30.9ms -> 44.3ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,944 MB/s**, SSE2 `find_byte` **38,326 MB/s**, statcache **110.4 -> 35.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **414.3 ms** to **44.3 ms** (**9.3x faster**, saving **740.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 568 ms | 108 ms | 357 ms | `ccache`: 108 ms · `sccache`: 122 ms | **121 ms** (2.9x) | **2.5 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 54 ms | 144 ms | `sccache`: 134 ms | **55 ms** (2.6x) | **3.6 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4192 ms | 3714 ms | 4192 ms | Gradle `--build-cache`: 3388 ms | — | **2.4 ms** (1740x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 492 ms | 137 ms | 372 ms | `ccache`: 133 ms · `sccache`: 155 ms | **172 ms** (2.2x) | **4.4 ms** (84x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 109 ms | 238 ms | `sccache`: 216 ms | **79 ms** (3.0x) | **4.7 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5260 ms | 5067 ms | 5260 ms | Gradle `--build-cache`: 4676 ms | — | **4.4 ms** (1204x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 343 ms | 94 ms | 350 ms | `ccache`: 101 ms · `sccache`: 114 ms | **94 ms** (3.7x) | **0.8 ms** (433x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 140 ms | 46 ms | 129 ms | `sccache`: 116 ms | **35 ms** (3.7x) | **1.5 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3913 ms | 3855 ms | 3913 ms | Gradle `--build-cache`: 3662 ms | — | **0.8 ms** (5016x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 377 ms | 140 ms | 384 ms | `ccache`: 139 ms · `sccache`: 157 ms | **130 ms** (2.9x) | **1.2 ms** (328x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 237 ms | 105 ms | 240 ms | `sccache`: 218 ms | **52 ms** (4.7x) | **1.8 ms** (136x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5317 ms | 5081 ms | 5317 ms | Gradle `--build-cache`: 4860 ms | — | **1.2 ms** (4254x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 864 ms | 224 ms | 726 ms | `ccache`: 388 ms · `sccache`: 273 ms | **268 ms** (2.7x) | **2.3 ms** (318x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 621 ms | 269 ms | 619 ms | `sccache`: 719 ms | **218 ms** (2.8x) | **3.6 ms** (173x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6013 ms | 6285 ms | 6013 ms | Gradle `--build-cache`: 5833 ms | — | **4.4 ms** (1370x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2252 ms | 269 ms | 2225 ms | `ccache`: 383 ms · `sccache`: 1012 ms | **312 ms** (7.1x) | **9.2 ms** (242x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 533 ms | 251 ms | 532 ms | `sccache`: 663 ms | **237 ms** (2.2x) | **9.0 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8495 ms | 8397 ms | 8495 ms | Gradle `--build-cache`: 7667 ms | — | **17.2 ms** (492x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **196**.
