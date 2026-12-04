# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b7888f7`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,885** (22x) | **16,355** (16x) | **1,052** (1.8x) MB/s | 340 MB/s | 172.3 -> **17.7 us** (9.8x) | 96.9 -> **10.4 ms** (**9.3x**) | 1x | 22.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,401** (24x) | **7,744** (7.8x) | **737** (1.18x) MB/s | 322 MB/s | 163.1 -> **13.8 us** (12x) | 144.1 -> **13.6 ms** (**11x**) | 1x | 52.1 MiB |
| **Linux x64 (GCC)** | ASM | **10,397** (20x) | **65,387** (16x) | **1,460** (3.1x) MB/s | 2,706 MB/s | 42.7 -> **7.8 us** (5.5x) | 15.2 -> **2.1 ms** (**7.2x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,975** (53x) | **16,778** (5.5x) | **1,011** (1.26x) MB/s | 3,009 MB/s | 43.0 -> **6.4 us** (6.7x) | 10.0 -> **1.3 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,385** (23x) | **16,327** (5.9x) | **1,075** (1.6x) MB/s | 788 MB/s | 54.1 -> **11.9 us** (4.5x) | 33.1 -> **4.9 ms** (**6.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,463** (21x) | **63,091** (16x) | **1,409** (3.1x) MB/s | 771 MB/s | 70.4 -> **16.9 us** (4.2x) | 405.1 -> **26.4 ms** (**15x**) | 2x | 5.8 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.0ms -> 10.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,463 MB/s**, SSE2 `find_byte` **63,091 MB/s**, statcache **70.4 -> 16.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **405.1 ms** to **26.4 ms** (**15.3x faster**, saving **757.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 573 ms | 166 ms | 550 ms | `ccache`: 162 ms · `sccache`: 185 ms | **196 ms** (2.8x) | **3.5 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 196 ms | 74 ms | 201 ms | `sccache`: 182 ms | **132 ms** (1.5x) | **4.7 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5566 ms | 5647 ms | 5566 ms | Gradle `--build-cache`: 4927 ms | — | **3.4 ms** (1637x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 385 ms | 142 ms | 375 ms | `ccache`: 142 ms · `sccache`: 157 ms | **176 ms** (2.1x) | **5.1 ms** (74x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 105 ms | 235 ms | `sccache`: 215 ms | **165 ms** (1.42x) | **5.6 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5151 ms | 5078 ms | 5151 ms | Gradle `--build-cache`: 4544 ms | — | **5.1 ms** (1004x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 124 ms | 358 ms | `ccache`: 133 ms · `sccache`: 138 ms | **124 ms** (2.9x) | **1.2 ms** (298x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 180 ms | 67 ms | 181 ms | `sccache`: 166 ms | **98 ms** (1.9x) | **1.9 ms** (96x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3978 ms | 3853 ms | 3978 ms | Gradle `--build-cache`: 3390 ms | — | **1.4 ms** (2763x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 232 ms | 77 ms | 234 ms | `ccache`: 82 ms · `sccache`: 86 ms | **76 ms** (3.1x) | **0.8 ms** (279x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 143 ms | 65 ms | 142 ms | `sccache`: 123 ms | **83 ms** (1.7x) | **1.2 ms** (117x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2514 ms | 2480 ms | 2514 ms | Gradle `--build-cache`: 2269 ms | — | **0.8 ms** (3104x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 652 ms | 162 ms | 696 ms | `ccache`: 322 ms · `sccache`: 284 ms | **347 ms** (2.0x) | **3.5 ms** (196x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 418 ms | 165 ms | 431 ms | `sccache`: 402 ms | **256 ms** (1.7x) | **2.4 ms** (183x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6868 ms | 4694 ms | 6868 ms | Gradle `--build-cache`: 3328 ms | — | **3.4 ms** (2020x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1344 ms | 192 ms | 1262 ms | `ccache`: 258 ms · `sccache`: 958 ms | **209 ms** (6.0x) | **4.8 ms** (261x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 375 ms | 175 ms | 375 ms | `sccache`: 521 ms | **280 ms** (1.34x) | **4.5 ms** (83x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5163 ms | 4908 ms | 5163 ms | Gradle `--build-cache`: 5617 ms | — | **8.3 ms** (623x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **136**.
