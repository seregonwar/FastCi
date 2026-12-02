# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0d3286e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,897** (21x) | **16,046** (16x) | **1,050** (1.8x) MB/s | 333 MB/s | 181.2 -> **21.2 us** (8.6x) | 114.5 -> **9.6 ms** (**12x**) | 1x | 22.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,201** (24x) | **7,702** (7.7x) | **736** (1.22x) MB/s | 297 MB/s | 171.7 -> **13.7 us** (13x) | 147.3 -> **12.2 ms** (**12x**) | 1x | 56.4 MiB |
| **Linux x64 (GCC)** | ASM | **10,272** (21x) | **62,647** (15x) | **1,463** (3.2x) MB/s | 2,763 MB/s | 42.4 -> **8.1 us** (5.3x) | 19.3 -> **2.1 ms** (**9.3x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,442** (49x) | **12,588** (4.0x) | **876** (1.24x) MB/s | 2,226 MB/s | 50.0 -> **6.0 us** (8.3x) | 24.7 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,449** (24x) | **16,484** (6.0x) | **1,201** (1.6x) MB/s | 1,735 MB/s | 55.1 -> **13.4 us** (4.1x) | 24.5 -> **4.7 ms** (**5.2x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,537** (21x) | **61,697** (15x) | **1,394** (3.1x) MB/s | 808 MB/s | 71.1 -> **23.6 us** (3.0x) | 405.7 -> **21.0 ms** (**19x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.9ms -> 9.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,537 MB/s**, SSE2 `find_byte` **61,697 MB/s**, statcache **71.1 -> 23.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **405.7 ms** to **21.0 ms** (**19.3x faster**, saving **769.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 584 ms | 169 ms | 570 ms | `ccache`: 174 ms · `sccache`: 187 ms | **389 ms** (1.47x) | **3.4 ms** (169x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 199 ms | 75 ms | 197 ms | `sccache`: 185 ms | **114 ms** (1.7x) | **4.7 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5650 ms | 5445 ms | 5650 ms | Gradle `--build-cache`: 5047 ms | — | **3.5 ms** (1596x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 502 ms | 137 ms | 371 ms | `ccache`: 165 ms · `sccache`: 152 ms | **279 ms** (1.33x) | **3.8 ms** (98x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 106 ms | 237 ms | `sccache`: 207 ms | **117 ms** (2.0x) | **4.9 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4707 ms | 4564 ms | 4707 ms | Gradle `--build-cache`: 4255 ms | — | **3.7 ms** (1269x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 377 ms | 130 ms | 381 ms | `ccache`: 136 ms · `sccache`: 145 ms | **145 ms** (2.6x) | **1.1 ms** (343x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 67 ms | 176 ms | `sccache`: 179 ms | **94 ms** (1.9x) | **1.9 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4065 ms | 3802 ms | 4065 ms | Gradle `--build-cache`: 3713 ms | — | **1.4 ms** (2967x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 367 ms | 136 ms | 363 ms | `ccache`: 133 ms · `sccache`: 152 ms | **138 ms** (2.6x) | **1.1 ms** (318x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 225 ms | 99 ms | 216 ms | `sccache`: 202 ms | **94 ms** (2.3x) | **1.8 ms** (121x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5003 ms | 4662 ms | 5003 ms | Gradle `--build-cache`: 4152 ms | — | **1.1 ms** (4428x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 656 ms | 172 ms | 818 ms | `ccache`: 296 ms · `sccache`: 243 ms | **248 ms** (3.3x) | **2.0 ms** (407x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 425 ms | 149 ms | 366 ms | `sccache`: 396 ms | **272 ms** (1.35x) | **2.6 ms** (140x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3226 ms | 3471 ms | 3226 ms | Gradle `--build-cache`: 2859 ms | — | **2.6 ms** (1255x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1297 ms | 203 ms | 1308 ms | `ccache`: 309 ms · `sccache`: 939 ms | **298 ms** (4.4x) | **5.4 ms** (242x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 356 ms | 169 ms | 361 ms | `sccache`: 503 ms | **215 ms** (1.7x) | **4.5 ms** (80x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4891 ms | 4697 ms | 4891 ms | Gradle `--build-cache`: 4369 ms | — | **11.7 ms** (420x) |

Total archived runs in [`history.json`](history.json): **95**.
