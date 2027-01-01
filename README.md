# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e5669ef`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,033** (26x) | **24,300** (19x) | **1,374** (1.8x) MB/s | 517 MB/s | 76.3 -> **8.4 us** (9.1x) | 66.3 -> **5.3 ms** (**12x**) | 1x | 19.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,404** (24x) | **8,027** (8.1x) | **738** (1.22x) MB/s | 295 MB/s | 103.0 -> **17.3 us** (5.9x) | 132.3 -> **13.4 ms** (**9.9x**) | 1x | 63.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,656** (21x) | **64,235** (17x) | **1,486** (2.0x) MB/s | 2,871 MB/s | 33.0 -> **4.8 us** (6.9x) | 10.0 -> **1.3 ms** (**7.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,590** (52x) | **16,684** (5.5x) | **1,010** (1.26x) MB/s | 3,025 MB/s | 42.7 -> **6.3 us** (6.8x) | 9.6 -> **1.2 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,330** (22x) | **15,769** (5.9x) | **894** (1.38x) MB/s | 631 MB/s | 56.3 -> **12.2 us** (4.6x) | 29.9 -> **4.7 ms** (**6.4x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,406** (21x) | **61,193** (15x) | **1,386** (3.1x) MB/s | 661 MB/s | 70.9 -> **18.8 us** (3.8x) | 373.0 -> **22.8 ms** (**16x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,406 MB/s**, SSE2 `find_byte` **61,193 MB/s**, statcache **70.9 -> 18.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **373.0 ms** to **22.8 ms** (**16.4x faster**, saving **700.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 368 ms | 101 ms | 331 ms | `ccache`: 97 ms · `sccache`: 109 ms | **112 ms** (3.0x) | **3.1 ms** (105x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 50 ms | 132 ms | `sccache`: 118 ms | **52 ms** (2.5x) | **4.3 ms** (31x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4116 ms | 3943 ms | 4116 ms | Gradle `--build-cache`: 3608 ms | — | **3.0 ms** (1367x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 414 ms | 135 ms | 368 ms | `ccache`: 130 ms · `sccache`: 145 ms | **148 ms** (2.5x) | **4.6 ms** (79x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 223 ms | 100 ms | 223 ms | `sccache`: 198 ms | **72 ms** (3.1x) | **5.3 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4692 ms | 4550 ms | 4692 ms | Gradle `--build-cache`: 4342 ms | — | **4.7 ms** (996x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 340 ms | 94 ms | 345 ms | `ccache`: 98 ms · `sccache`: 108 ms | **82 ms** (4.2x) | **0.9 ms** (396x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 145 ms | 52 ms | 136 ms | `sccache`: 113 ms | **35 ms** (3.9x) | **1.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4008 ms | 3998 ms | 4008 ms | Gradle `--build-cache`: 3466 ms | — | **0.8 ms** (4771x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 239 ms | 83 ms | 243 ms | `ccache`: 79 ms · `sccache`: 90 ms | **62 ms** (3.9x) | **0.9 ms** (282x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 153 ms | 72 ms | 153 ms | `sccache`: 142 ms | **33 ms** (4.7x) | **1.3 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2696 ms | 2665 ms | 2696 ms | Gradle `--build-cache`: 2417 ms | — | **0.8 ms** (3210x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 889 ms | 197 ms | 650 ms | `ccache`: 235 ms · `sccache`: 212 ms | **142 ms** (4.6x) | **2.4 ms** (268x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 392 ms | 154 ms | 390 ms | `sccache`: 379 ms | **153 ms** (2.6x) | **3.0 ms** (132x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3773 ms | 4464 ms | 3773 ms | Gradle `--build-cache`: 3738 ms | — | **3.8 ms** (985x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1351 ms | 194 ms | 1370 ms | `ccache`: 272 ms · `sccache`: 713 ms | **220 ms** (6.2x) | **3.5 ms** (395x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 416 ms | 179 ms | 405 ms | `sccache`: 523 ms | **169 ms** (2.4x) | **3.1 ms** (131x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5647 ms | 5481 ms | 5647 ms | Gradle `--build-cache`: 5109 ms | — | **4.4 ms** (1286x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **216**.
