# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`35d4d96`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,561** (26x) | **22,763** (19x) | **1,306** (1.8x) MB/s | 504 MB/s | 68.1 -> **8.4 us** (8.1x) | 62.5 -> **5.8 ms** (**11x**) | 1x | 18.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,317** (24x) | **8,034** (8.0x) | **736** (1.25x) MB/s | 289 MB/s | 100.4 -> **17.8 us** (5.6x) | 140.0 -> **12.8 ms** (**11x**) | 1x | 54.8 MiB |
| **Linux x64 (GCC)** | ASM | **8,923** (20x) | **46,646** (13x) | **1,529** (2.1x) MB/s | 2,339 MB/s | 40.5 -> **9.1 us** (4.5x) | 15.7 -> **2.3 ms** (**6.9x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,313** (47x) | **12,713** (4.0x) | **878** (1.24x) MB/s | 2,129 MB/s | 53.1 -> **8.3 us** (6.4x) | 17.8 -> **2.1 ms** (**8.5x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,497** (23x) | **14,742** (6.3x) | **1,116** (2.0x) MB/s | 807 MB/s | 72.1 -> **16.6 us** (4.3x) | 60.5 -> **13.7 ms** (**4.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,095** (21x) | **26,828** (9.2x) | **1,211** (2.1x) MB/s | 473 MB/s | 100.0 -> **29.8 us** (3.4x) | 656.3 -> **45.9 ms** (**14x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 37.7x -> 24.1x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 7.8ms -> 12.8ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 7.3ms -> 13.7ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 30.5ms -> 45.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,095 MB/s**, SSE2 `find_byte` **26,828 MB/s**, statcache **100.0 -> 29.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **656.3 ms** to **45.9 ms** (**14.3x faster**, saving **1220.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 470 ms | 96 ms | 347 ms | `ccache`: 102 ms · `sccache`: 115 ms | **118 ms** (2.9x) | **2.1 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 145 ms | 52 ms | 141 ms | `sccache`: 119 ms | **51 ms** (2.8x) | **3.4 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4168 ms | 3891 ms | 4168 ms | Gradle `--build-cache`: 3347 ms | — | **2.4 ms** (1715x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 494 ms | 141 ms | 390 ms | `ccache`: 136 ms · `sccache`: 159 ms | **169 ms** (2.3x) | **4.7 ms** (83x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 108 ms | 241 ms | `sccache`: 218 ms | **79 ms** (3.0x) | **4.7 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5208 ms | 5391 ms | 5208 ms | Gradle `--build-cache`: 4732 ms | — | **3.6 ms** (1439x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 463 ms | 149 ms | 471 ms | `ccache`: 146 ms · `sccache`: 164 ms | **136 ms** (3.5x) | **1.3 ms** (368x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 184 ms | 69 ms | 181 ms | `sccache`: 175 ms | **50 ms** (3.6x) | **2.0 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4485 ms | 4572 ms | 4485 ms | Gradle `--build-cache`: 4303 ms | — | **1.5 ms** (3030x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 386 ms | 144 ms | 387 ms | `ccache`: 139 ms · `sccache`: 162 ms | **133 ms** (2.9x) | **1.2 ms** (317x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 250 ms | 108 ms | 243 ms | `sccache`: 223 ms | **51 ms** (4.7x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5450 ms | 5397 ms | 5450 ms | Gradle `--build-cache`: 5042 ms | — | **1.3 ms** (4067x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1350 ms | 223 ms | 1506 ms | `ccache`: 512 ms · `sccache`: 407 ms | **414 ms** (3.6x) | **2.4 ms** (620x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 675 ms | 257 ms | 634 ms | `sccache`: 615 ms | **229 ms** (2.8x) | **4.7 ms** (136x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6763 ms | 6156 ms | 6763 ms | Gradle `--build-cache`: 4991 ms | — | **6.9 ms** (975x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2988 ms | 1100 ms | 2958 ms | `ccache`: 400 ms · `sccache`: 974 ms | **612 ms** (4.8x) | **9.7 ms** (307x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 574 ms | 261 ms | 515 ms | `sccache`: 726 ms | **222 ms** (2.3x) | **8.9 ms** (58x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7981 ms | 7921 ms | 7981 ms | Gradle `--build-cache`: 7559 ms | — | **15.8 ms** (506x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **190**.
