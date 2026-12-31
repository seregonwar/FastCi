# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`14bc3c3`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,888** (22x) | **16,037** (16x) | **1,046** (1.8x) MB/s | 336 MB/s | 103.8 -> **18.2 us** (5.7x) | 93.7 -> **8.4 ms** (**11x**) | 1x | 17.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,377** (24x) | **7,844** (8.0x) | **740** (1.23x) MB/s | 320 MB/s | 97.9 -> **14.7 us** (6.6x) | 140.6 -> **8.8 ms** (**16x**) | 1x | 46.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,976** (21x) | **45,473** (13x) | **1,535** (2.1x) MB/s | 2,347 MB/s | 41.6 -> **9.0 us** (4.6x) | 15.2 -> **2.2 ms** (**7.0x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,002** (48x) | **12,447** (4.2x) | **878** (1.24x) MB/s | 2,605 MB/s | 51.7 -> **8.3 us** (6.3x) | 15.5 -> **1.9 ms** (**8.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,376** (22x) | **16,304** (6.1x) | **1,161** (1.6x) MB/s | 1,285 MB/s | 56.7 -> **12.0 us** (4.7x) | 28.7 -> **5.2 ms** (**5.5x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,824** (18x) | **56,338** (17x) | **1,284** (1.9x) MB/s | 461 MB/s | 72.0 -> **18.3 us** (3.9x) | 399.2 -> **28.1 ms** (**14x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,824 MB/s**, SSE2 `find_byte` **56,338 MB/s**, statcache **72.0 -> 18.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **399.2 ms** to **28.1 ms** (**14.2x faster**, saving **742.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 763 ms | 162 ms | 562 ms | `ccache`: 166 ms · `sccache`: 189 ms | **205 ms** (2.7x) | **3.3 ms** (169x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 207 ms | 80 ms | 209 ms | `sccache`: 202 ms | **84 ms** (2.5x) | **4.4 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5989 ms | 5794 ms | 5989 ms | Gradle `--build-cache`: 5387 ms | — | **3.8 ms** (1584x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 581 ms | 134 ms | 355 ms | `ccache`: 130 ms · `sccache`: 162 ms | **165 ms** (2.2x) | **4.4 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 229 ms | 103 ms | 232 ms | `sccache`: 197 ms | **71 ms** (3.2x) | **4.2 ms** (55x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4908 ms | 4733 ms | 4908 ms | Gradle `--build-cache`: 4486 ms | — | **4.2 ms** (1177x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 474 ms | 142 ms | 427 ms | `ccache`: 141 ms · `sccache`: 157 ms | **136 ms** (3.1x) | **1.3 ms** (324x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 177 ms | 67 ms | 176 ms | `sccache`: 169 ms | **50 ms** (3.5x) | **2.0 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4350 ms | 4223 ms | 4350 ms | Gradle `--build-cache`: 3885 ms | — | **1.5 ms** (2939x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 404 ms | 133 ms | 362 ms | `ccache`: 134 ms · `sccache`: 150 ms | **125 ms** (2.9x) | **1.2 ms** (301x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 101 ms | 230 ms | `sccache`: 201 ms | **48 ms** (4.8x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4920 ms | 4924 ms | 4920 ms | Gradle `--build-cache`: 4531 ms | — | **1.2 ms** (4170x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 637 ms | 150 ms | 718 ms | `ccache`: 259 ms · `sccache`: 232 ms | **196 ms** (3.7x) | **2.1 ms** (334x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 419 ms | 153 ms | 376 ms | `sccache`: 369 ms | **159 ms** (2.4x) | **2.5 ms** (154x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4988 ms | 3617 ms | 4988 ms | Gradle `--build-cache`: 3794 ms | — | **4.9 ms** (1012x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1608 ms | 223 ms | 1597 ms | `ccache`: 305 ms · `sccache`: 735 ms | **252 ms** (6.3x) | **5.8 ms** (278x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 437 ms | 194 ms | 423 ms | `sccache`: 534 ms | **176 ms** (2.4x) | **5.4 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6953 ms | 6794 ms | 6953 ms | Gradle `--build-cache`: 6382 ms | — | **8.9 ms** (778x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **193**.
