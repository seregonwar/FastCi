# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`32eb2ec`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,576** (24x) | **17,337** (16x) | **1,047** (1.7x) MB/s | 406 MB/s | 92.9 -> **13.7 us** (6.8x) | 75.2 -> **7.1 ms** (**11x**) | 1x | 19.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,232** (24x) | **7,342** (7.3x) | **731** (1.18x) MB/s | 286 MB/s | 114.6 -> **18.8 us** (6.1x) | 155.9 -> **13.0 ms** (**12x**) | 1x | 51.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,393** (21x) | **56,870** (16x) | **1,460** (2.0x) MB/s | 2,577 MB/s | 34.6 -> **4.9 us** (7.1x) | 10.3 -> **1.4 ms** (**7.3x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,045** (48x) | **12,744** (4.3x) | **879** (1.25x) MB/s | 2,534 MB/s | 51.4 -> **8.2 us** (6.3x) | 14.0 -> **1.8 ms** (**7.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,481** (22x) | **15,564** (5.9x) | **1,201** (1.7x) MB/s | 1,109 MB/s | 64.7 -> **22.9 us** (2.8x) | 27.2 -> **4.7 ms** (**5.8x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,123** (21x) | **43,780** (13x) | **1,460** (2.0x) MB/s | 590 MB/s | 74.3 -> **22.6 us** (3.3x) | 398.9 -> **37.7 ms** (**11x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,123 MB/s**, SSE2 `find_byte` **43,780 MB/s**, statcache **74.3 -> 22.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **398.9 ms** to **37.7 ms** (**10.6x faster**, saving **722.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 511 ms | 133 ms | 501 ms | `ccache`: 140 ms · `sccache`: 146 ms | **157 ms** (3.2x) | **3.6 ms** (138x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 174 ms | 63 ms | 174 ms | `sccache`: 147 ms | **66 ms** (2.6x) | **5.0 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5434 ms | 4791 ms | 5434 ms | Gradle `--build-cache`: 4872 ms | — | **3.3 ms** (1632x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 440 ms | 150 ms | 405 ms | `ccache`: 144 ms · `sccache`: 165 ms | **192 ms** (2.1x) | **5.0 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 258 ms | 114 ms | 259 ms | `sccache`: 234 ms | **83 ms** (3.1x) | **5.9 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5450 ms | 5168 ms | 5450 ms | Gradle `--build-cache`: 4670 ms | — | **4.4 ms** (1233x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 105 ms | 356 ms | `ccache`: 106 ms · `sccache`: 120 ms | **101 ms** (3.5x) | **0.9 ms** (404x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 158 ms | 57 ms | 149 ms | `sccache`: 134 ms | **40 ms** (3.7x) | **1.7 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4066 ms | 4059 ms | 4066 ms | Gradle `--build-cache`: 3735 ms | — | **0.8 ms** (4899x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 350 ms | 130 ms | 355 ms | `ccache`: 124 ms · `sccache`: 142 ms | **117 ms** (3.0x) | **1.1 ms** (317x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 214 ms | 97 ms | 219 ms | `sccache`: 188 ms | **45 ms** (4.9x) | **1.7 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4464 ms | 4296 ms | 4464 ms | Gradle `--build-cache`: 4066 ms | — | **1.1 ms** (3915x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 780 ms | 174 ms | 892 ms | `ccache`: 337 ms · `sccache`: 329 ms | **261 ms** (3.4x) | **2.1 ms** (421x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 419 ms | 172 ms | 434 ms | `sccache`: 372 ms | **217 ms** (2.0x) | **2.9 ms** (148x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4040 ms | 3230 ms | 4040 ms | Gradle `--build-cache`: 5329 ms | — | **11.0 ms** (367x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1646 ms | 214 ms | 1671 ms | `ccache`: 291 ms · `sccache`: 765 ms | **255 ms** (6.6x) | **6.4 ms** (261x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 440 ms | 217 ms | 434 ms | `sccache`: 506 ms | **169 ms** (2.6x) | **6.5 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6291 ms | 6126 ms | 6291 ms | Gradle `--build-cache`: 5598 ms | — | **10.6 ms** (593x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **203**.
