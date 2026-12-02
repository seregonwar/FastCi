# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`3895896`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,562** (26x) | **23,028** (19x) | **1,304** (1.8x) MB/s | 502 MB/s | 91.0 -> **10.1 us** (9.0x) | 73.2 -> **6.7 ms** (**11x**) | 1x | 21.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,171** (24x) | **7,658** (7.7x) | **738** (1.19x) MB/s | 311 MB/s | 171.2 -> **14.1 us** (12x) | 157.8 -> **12.4 ms** (**13x**) | 1x | 43.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,391** (21x) | **64,209** (17x) | **1,459** (2.0x) MB/s | 2,689 MB/s | 32.5 -> **4.2 us** (7.7x) | 16.9 -> **1.4 ms** (**12x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,384** (47x) | **12,610** (4.0x) | **879** (1.24x) MB/s | 2,482 MB/s | 50.0 -> **6.0 us** (8.3x) | 21.1 -> **2.0 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,542** (24x) | **16,713** (5.9x) | **1,205** (1.6x) MB/s | 1,605 MB/s | 57.4 -> **13.6 us** (4.2x) | 25.4 -> **4.6 ms** (**5.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,067** (21x) | **30,809** (14x) | **1,230** (2.1x) MB/s | 479 MB/s | 126.8 -> **52.1 us** (2.4x) | 372.3 -> **44.6 ms** (**8.3x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,067 MB/s**, SSE2 `find_byte` **30,809 MB/s**, statcache **126.8 -> 52.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **372.3 ms** to **44.6 ms** (**8.3x faster**, saving **655.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 556 ms | 105 ms | 400 ms | `ccache`: 111 ms | **231 ms** (1.7x) | **2.4 ms** (170x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 145 ms | 51 ms | 138 ms | `sccache`: n/a | **85 ms** (1.6x) | **3.4 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3684 ms | 3642 ms | 3684 ms | Gradle `--build-cache`: 3577 ms | — | **2.5 ms** (1468x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 421 ms | 147 ms | 378 ms | `ccache`: 138 ms | **291 ms** (1.30x) | **3.9 ms** (98x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 110 ms | 247 ms | `sccache`: n/a | **124 ms** (2.0x) | **5.2 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5022 ms | 4778 ms | 5022 ms | Gradle `--build-cache`: 4869 ms | — | **4.8 ms** (1035x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 105 ms | 354 ms | `ccache`: 108 ms | **114 ms** (3.1x) | **0.8 ms** (459x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 156 ms | 53 ms | 146 ms | `sccache`: 124 ms | **71 ms** (2.1x) | **1.6 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4036 ms | 4037 ms | 4036 ms | Gradle `--build-cache`: 3598 ms | — | **0.8 ms** (4983x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 365 ms | 139 ms | 375 ms | `ccache`: 135 ms | **138 ms** (2.7x) | **1.1 ms** (353x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 227 ms | 97 ms | 226 ms | `sccache`: 201 ms | **103 ms** (2.2x) | **1.8 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4867 ms | 4795 ms | 4867 ms | Gradle `--build-cache`: 4387 ms | — | **1.2 ms** (3989x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 571 ms | 142 ms | 569 ms | `ccache`: 236 ms | **246 ms** (2.3x) | **2.0 ms** (289x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 352 ms | 138 ms | 350 ms | `sccache`: 380 ms | **290 ms** (1.21x) | **2.6 ms** (137x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3064 ms | 3141 ms | 3064 ms | Gradle `--build-cache`: 2965 ms | — | **2.4 ms** (1298x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2262 ms | 292 ms | 2269 ms | `ccache`: 425 ms | **2328 ms** (0.97x) | **10.7 ms** (212x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 511 ms | 249 ms | 500 ms | `sccache`: n/a | **314 ms** (1.6x) | **9.4 ms** (53x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8226 ms | 7904 ms | 8226 ms | Gradle `--build-cache`: 7483 ms | — | **16.5 ms** (499x) |

Total archived runs in [`history.json`](history.json): **83**.
