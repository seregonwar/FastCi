# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`441ae5a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,844** (20x) | **20,052** (17x) | **1,328** (1.9x) MB/s | 447 MB/s | 167.5 -> **61.6 us** (2.7x) | 97.5 -> **8.9 ms** (**11x**) | 1x | 22.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,339** (24x) | **7,907** (8.0x) | **731** (1.20x) MB/s | 295 MB/s | 230.8 -> **69.9 us** (3.3x) | 146.0 -> **13.6 ms** (**11x**) | 1x | 60.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,906** (21x) | **38,804** (13x) | **1,283** (2.1x) MB/s | 1,843 MB/s | 74.5 -> **37.1 us** (2.0x) | 19.4 -> **3.0 ms** (**6.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,442** (49x) | **12,733** (4.1x) | **876** (1.24x) MB/s | 2,321 MB/s | 73.6 -> **29.4 us** (2.5x) | 15.2 -> **2.0 ms** (**7.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,787** (25x) | **5,527** (3.5x) | **791** (1.5x) MB/s | 727 MB/s | 187.9 -> **76.6 us** (2.5x) | 60.0 -> **9.0 ms** (**6.7x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,239** (18x) | **33,994** (12x) | **1,087** (1.9x) MB/s | 459 MB/s | 125.9 -> **56.5 us** (2.2x) | 451.2 -> **41.5 ms** (**11x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.3x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.5ms -> 8.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,239 MB/s**, SSE2 `find_byte` **33,994 MB/s**, statcache **125.9 -> 56.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **451.2 ms** to **41.5 ms** (**10.9x faster**, saving **819.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 711 ms | 146 ms | 447 ms | `ccache`: 151 ms · `sccache`: 172 ms | **190 ms** (2.4x) | **3.5 ms** (129x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 191 ms | 72 ms | 179 ms | `sccache`: 173 ms | **120 ms** (1.50x) | **4.1 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4404 ms | 4623 ms | 4404 ms | Gradle `--build-cache`: 4266 ms | — | **3.0 ms** (1444x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 404 ms | 142 ms | 387 ms | `ccache`: 138 ms · `sccache`: 162 ms | **188 ms** (2.1x) | **5.2 ms** (74x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 244 ms | 111 ms | 243 ms | `sccache`: 223 ms | **171 ms** (1.42x) | **5.8 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5281 ms | 5198 ms | 5281 ms | Gradle `--build-cache`: 4828 ms | — | **3.9 ms** (1354x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 552 ms | 160 ms | 572 ms | `ccache`: 160 ms · `sccache`: 180 ms | **151 ms** (3.8x) | **1.4 ms** (406x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 200 ms | 80 ms | 200 ms | `sccache`: 181 ms | **108 ms** (1.8x) | **2.4 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5435 ms | 5406 ms | 5435 ms | Gradle `--build-cache`: 5146 ms | — | **1.7 ms** (3235x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 134 ms | 362 ms | `ccache`: 134 ms · `sccache`: 147 ms | **128 ms** (2.8x) | **1.2 ms** (294x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 100 ms | 224 ms | `sccache`: 201 ms | **133 ms** (1.7x) | **1.7 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4924 ms | 4815 ms | 4924 ms | Gradle `--build-cache`: 4496 ms | — | **1.2 ms** (3971x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1092 ms | 243 ms | 1012 ms | `ccache`: 491 ms · `sccache`: 369 ms | **371 ms** (2.7x) | **2.9 ms** (355x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 472 ms | 184 ms | 551 ms | `sccache`: 539 ms | **358 ms** (1.5x) | **3.1 ms** (176x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4919 ms | 9141 ms | 4919 ms | Gradle `--build-cache`: 4333 ms | — | **3.5 ms** (1426x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2021 ms | 288 ms | 2055 ms | `ccache`: 415 ms · `sccache`: 1364 ms | **309 ms** (6.6x) | **7.1 ms** (291x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 519 ms | 236 ms | 521 ms | `sccache`: 730 ms | **381 ms** (1.37x) | **7.1 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7764 ms | 7619 ms | 7764 ms | Gradle `--build-cache`: 7070 ms | — | **10.9 ms** (709x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **133**.
