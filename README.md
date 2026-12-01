# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`78a3146`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,362** (26x) | **22,384** (18x) | **1,293** (1.8x) MB/s | 491 MB/s | 113.3 -> **1.2 us** (97x) | 73.4 -> **7.1 ms** (**10x**) | 1x | 23.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,678** (25x) | **7,923** (7.9x) | **739** (1.19x) MB/s | 315 MB/s | 153.3 -> **1.2 us** (125x) | 153.8 -> **13.5 ms** (**11x**) | 1x | 57.4 MiB |
| **Linux x64 (GCC)** | ASM | **11,154** (21x) | **68,551** (16x) | **1,535** (3.2x) MB/s | 2,936 MB/s | 33.5 -> **1.0 us** (33x) | 17.8 -> **1.8 ms** (**9.8x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,105** (48x) | **12,673** (4.3x) | **877** (1.24x) MB/s | 2,420 MB/s | 45.1 -> **0.7 us** (67x) | 20.3 -> **2.1 ms** (**9.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,469** (24x) | **15,113** (5.9x) | **844** (1.23x) MB/s | 810 MB/s | 48.8 -> **1.1 us** (43x) | 46.3 -> **6.2 ms** (**7.4x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,959** (21x) | **39,722** (14x) | **1,221** (2.1x) MB/s | 479 MB/s | 76.7 -> **4.7 us** (16x) | 372.0 -> **37.9 ms** (**9.8x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,959 MB/s**, SSE2 `find_byte` **39,722 MB/s**, statcache **76.7 -> 4.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **372.0 ms** to **37.9 ms** (**9.8x faster**, saving **668.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 810 ms | 105 ms | 348 ms | `ccache`: 105 ms | **209 ms** (1.7x) | **2.0 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 53 ms | 147 ms | `sccache`: n/a | **64 ms** (2.3x) | **3.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4193 ms | 3755 ms | 4193 ms | Gradle `--build-cache`: 3715 ms | — | **2.2 ms** (1897x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 413 ms | 142 ms | 1777 ms | `ccache`: 132 ms | **254 ms** (7.0x) | **3.7 ms** (480x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 226 ms | 101 ms | 226 ms | `sccache`: n/a | **75 ms** (3.0x) | **4.3 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4831 ms | 4718 ms | 4831 ms | Gradle `--build-cache`: 4443 ms | — | **3.9 ms** (1229x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 121 ms | 354 ms | `ccache`: 126 ms | **130 ms** (2.7x) | **1.0 ms** (365x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 158 ms | 59 ms | 163 ms | `sccache`: 148 ms | **57 ms** (2.9x) | **1.8 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3585 ms | 3450 ms | 3585 ms | Gradle `--build-cache`: 3373 ms | — | **1.2 ms** (2891x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 383 ms | 143 ms | 386 ms | `ccache`: 140 ms | **143 ms** (2.7x) | **1.0 ms** (398x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 264 ms | 108 ms | 239 ms | `sccache`: 203 ms | **56 ms** (4.3x) | **1.8 ms** (135x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5006 ms | 4971 ms | 5006 ms | Gradle `--build-cache`: 4671 ms | — | **1.1 ms** (4430x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 985 ms | 240 ms | 871 ms | `ccache`: 363 ms | **422 ms** (2.1x) | **1.4 ms** (613x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 602 ms | 214 ms | 653 ms | `sccache`: 692 ms | **250 ms** (2.6x) | **2.6 ms** (255x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6751 ms | 4851 ms | 6751 ms | Gradle `--build-cache`: 5569 ms | — | **3.1 ms** (2178x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2257 ms | 298 ms | 2233 ms | `ccache`: 394 ms | **2328 ms** (0.96x) | **7.7 ms** (291x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 496 ms | 229 ms | 488 ms | `sccache`: n/a | **209 ms** (2.3x) | **8.3 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8090 ms | 7850 ms | 8090 ms | Gradle `--build-cache`: 7229 ms | — | **14.6 ms** (554x) |

Total archived runs in [`history.json`](history.json): **39**.
