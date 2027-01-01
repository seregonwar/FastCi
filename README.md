# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0cbf621`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,978** (21x) | **20,127** (17x) | **1,308** (1.8x) MB/s | 447 MB/s | 88.3 -> **16.3 us** (5.4x) | 90.2 -> **8.0 ms** (**11x**) | 1x | 26.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,255** (24x) | **7,902** (8.0x) | **729** (1.16x) MB/s | 289 MB/s | 120.1 -> **38.0 us** (3.2x) | 164.3 -> **13.2 ms** (**12x**) | 1x | 55.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,978** (21x) | **37,824** (14x) | **1,275** (2.2x) MB/s | 1,881 MB/s | 47.0 -> **9.6 us** (4.9x) | 19.0 -> **3.0 ms** (**6.3x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,497** (47x) | **12,603** (4.0x) | **879** (1.25x) MB/s | 2,304 MB/s | 53.0 -> **8.2 us** (6.5x) | 16.2 -> **2.0 ms** (**8.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,738** (19x) | **16,107** (5.9x) | **1,336** (1.7x) MB/s | 1,406 MB/s | 48.4 -> **11.0 us** (4.4x) | 25.9 -> **4.4 ms** (**5.9x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,162** (21x) | **45,232** (13x) | **1,470** (2.0x) MB/s | 603 MB/s | 74.6 -> **22.2 us** (3.4x) | 371.4 -> **30.0 ms** (**12x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,162 MB/s**, SSE2 `find_byte` **45,232 MB/s**, statcache **74.6 -> 22.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **371.4 ms** to **30.0 ms** (**12.4x faster**, saving **682.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 454 ms | 141 ms | 431 ms | `ccache`: 144 ms · `sccache`: 158 ms | **154 ms** (2.8x) | **4.3 ms** (101x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 173 ms | 75 ms | 174 ms | `sccache`: 165 ms | **68 ms** (2.6x) | **4.7 ms** (37x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4162 ms | 4393 ms | 4162 ms | Gradle `--build-cache`: 4039 ms | — | **3.6 ms** (1159x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 429 ms | 145 ms | 384 ms | `ccache`: 137 ms · `sccache`: 158 ms | **169 ms** (2.3x) | **5.2 ms** (74x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 256 ms | 112 ms | 255 ms | `sccache`: 229 ms | **84 ms** (3.0x) | **5.8 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5331 ms | 5350 ms | 5331 ms | Gradle `--build-cache`: 4874 ms | — | **5.1 ms** (1053x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 554 ms | 156 ms | 552 ms | `ccache`: 162 ms · `sccache`: 181 ms | **134 ms** (4.1x) | **1.5 ms** (363x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 202 ms | 75 ms | 200 ms | `sccache`: 183 ms | **56 ms** (3.6x) | **2.3 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5911 ms | 5932 ms | 5911 ms | Gradle `--build-cache`: 5155 ms | — | **1.7 ms** (3397x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 367 ms | 138 ms | 374 ms | `ccache`: 132 ms · `sccache`: 152 ms | **110 ms** (3.4x) | **1.2 ms** (307x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 104 ms | 231 ms | `sccache`: 207 ms | **48 ms** (4.8x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4985 ms | 4859 ms | 4985 ms | Gradle `--build-cache`: 4561 ms | — | **1.2 ms** (4155x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 432 ms | 154 ms | 426 ms | `ccache`: 183 ms · `sccache`: 150 ms | **174 ms** (2.4x) | **1.6 ms** (266x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 334 ms | 135 ms | 324 ms | `sccache`: 343 ms | **132 ms** (2.5x) | **2.3 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2627 ms | 2826 ms | 2627 ms | Gradle `--build-cache`: 2591 ms | — | **2.5 ms** (1072x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1516 ms | 219 ms | 1490 ms | `ccache`: 257 ms · `sccache`: 679 ms | **216 ms** (6.9x) | **3.8 ms** (397x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 397 ms | 167 ms | 365 ms | `sccache`: 467 ms | **144 ms** (2.5x) | **3.4 ms** (108x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5983 ms | 5833 ms | 5983 ms | Gradle `--build-cache`: 5455 ms | — | **5.0 ms** (1204x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **228**.
