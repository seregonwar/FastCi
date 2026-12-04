# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`859f3da`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,556** (26x) | **22,794** (19x) | **1,308** (1.8x) MB/s | 473 MB/s | 68.7 -> **8.7 us** (7.9x) | 63.8 -> **5.4 ms** (**12x**) | 1x | 18.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,529** (24x) | **7,522** (7.8x) | **735** (1.24x) MB/s | 310 MB/s | 99.8 -> **16.0 us** (6.2x) | 123.6 -> **10.1 ms** (**12x**) | 1x | 48.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,577** (21x) | **64,201** (17x) | **1,476** (2.0x) MB/s | 2,894 MB/s | 32.9 -> **4.7 us** (7.0x) | 11.0 -> **1.3 ms** (**8.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,498** (47x) | **12,705** (4.1x) | **875** (1.24x) MB/s | 2,354 MB/s | 52.6 -> **8.1 us** (6.5x) | 16.0 -> **2.0 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,371** (21x) | **16,690** (6.0x) | **1,194** (1.7x) MB/s | 1,297 MB/s | 52.8 -> **11.7 us** (4.5x) | 27.9 -> **4.6 ms** (**6.0x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,400** (18x) | **38,697** (24x) | **1,075** (1.9x) MB/s | 448 MB/s | 92.3 -> **23.4 us** (3.9x) | 445.0 -> **40.3 ms** (**11x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,400 MB/s**, SSE2 `find_byte` **38,697 MB/s**, statcache **92.3 -> 23.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **445.0 ms** to **40.3 ms** (**11.1x faster**, saving **809.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 454 ms | 104 ms | 350 ms | `ccache`: 107 ms · `sccache`: 119 ms | **123 ms** (2.9x) | **2.2 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 53 ms | 146 ms | `sccache`: 127 ms | **92 ms** (1.6x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3736 ms | 3556 ms | 3736 ms | Gradle `--build-cache`: 3421 ms | — | **1.9 ms** (1976x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 355 ms | 130 ms | 350 ms | `ccache`: 126 ms · `sccache`: 142 ms | **167 ms** (2.1x) | **4.1 ms** (85x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 217 ms | 101 ms | 218 ms | `sccache`: 190 ms | **147 ms** (1.48x) | **4.3 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4690 ms | 4607 ms | 4690 ms | Gradle `--build-cache`: 4229 ms | — | **3.4 ms** (1400x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 342 ms | 94 ms | 346 ms | `ccache`: 100 ms · `sccache`: 116 ms | **95 ms** (3.6x) | **0.8 ms** (412x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 50 ms | 136 ms | `sccache`: 122 ms | **74 ms** (1.8x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4145 ms | 4119 ms | 4145 ms | Gradle `--build-cache`: 3516 ms | — | **0.8 ms** (4994x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 379 ms | 141 ms | 378 ms | `ccache`: 137 ms · `sccache`: 158 ms | **130 ms** (2.9x) | **1.2 ms** (315x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 242 ms | 108 ms | 237 ms | `sccache`: 215 ms | **143 ms** (1.7x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5157 ms | 5091 ms | 5157 ms | Gradle `--build-cache`: 4809 ms | — | **1.3 ms** (4093x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 559 ms | 138 ms | 621 ms | `ccache`: 234 ms · `sccache`: 265 ms | **276 ms** (2.3x) | **1.9 ms** (332x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 384 ms | 144 ms | 372 ms | `sccache`: 389 ms | **252 ms** (1.47x) | **2.3 ms** (162x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5353 ms | 4074 ms | 5353 ms | Gradle `--build-cache`: 3050 ms | — | **3.2 ms** (1652x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2092 ms | 302 ms | 2134 ms | `ccache`: 1523 ms · `sccache`: 2456 ms | **366 ms** (5.8x) | **7.9 ms** (270x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 552 ms | 244 ms | 562 ms | `sccache`: 812 ms | **423 ms** (1.33x) | **7.2 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8256 ms | 8173 ms | 8256 ms | Gradle `--build-cache`: 7754 ms | — | **12.2 ms** (679x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **148**.
