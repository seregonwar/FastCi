# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c624e5e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,847** (21x) | **15,546** (15x) | **1,046** (1.8x) MB/s | 316 MB/s | 186.6 -> **21.0 us** (8.9x) | 101.1 -> **10.9 ms** (**9.3x**) | 1x | 24.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,200** (24x) | **7,596** (8.1x) | **738** (1.24x) MB/s | 315 MB/s | 171.6 -> **13.6 us** (13x) | 138.5 -> **12.3 ms** (**11x**) | 1x | 52.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,420** (21x) | **64,205** (17x) | **1,477** (2.0x) MB/s | 2,667 MB/s | 32.8 -> **4.3 us** (7.7x) | 10.8 -> **1.4 ms** (**7.7x**) | 1x | 13.7 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,373** (49x) | **12,754** (4.3x) | **876** (1.24x) MB/s | 2,412 MB/s | 49.8 -> **6.1 us** (8.1x) | 16.8 -> **2.2 ms** (**7.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,022** (21x) | **9,748** (3.9x) | **1,174** (1.6x) MB/s | 770 MB/s | 221.3 -> **28.2 us** (7.9x) | 41.1 -> **6.5 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,400** (18x) | **36,243** (19x) | **1,083** (1.9x) MB/s | 454 MB/s | 104.9 -> **33.6 us** (3.1x) | 429.5 -> **36.2 ms** (**12x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.5ms -> 10.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,400 MB/s**, SSE2 `find_byte` **36,243 MB/s**, statcache **104.9 -> 33.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **429.5 ms** to **36.2 ms** (**11.8x faster**, saving **786.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 787 ms | 169 ms | 585 ms | `ccache`: 171 ms · `sccache`: 189 ms | **386 ms** (1.5x) | **3.5 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 219 ms | 84 ms | 219 ms | `sccache`: 204 ms | **161 ms** (1.36x) | **4.7 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5622 ms | 5655 ms | 5622 ms | Gradle `--build-cache`: 5051 ms | — | **3.6 ms** (1575x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 385 ms | 139 ms | 379 ms | `ccache`: 133 ms · `sccache`: 153 ms | **285 ms** (1.33x) | **4.2 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 236 ms | 106 ms | 232 ms | `sccache`: 210 ms | **167 ms** (1.39x) | **5.1 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5028 ms | 4848 ms | 5028 ms | Gradle `--build-cache`: 4570 ms | — | **4.2 ms** (1194x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 110 ms | 356 ms | `ccache`: 106 ms · `sccache`: 117 ms | **116 ms** (3.1x) | **0.8 ms** (445x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 54 ms | 159 ms | `sccache`: 138 ms | **83 ms** (1.9x) | **1.7 ms** (95x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4079 ms | 3873 ms | 4079 ms | Gradle `--build-cache`: 3906 ms | — | **0.8 ms** (4914x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 375 ms | 139 ms | 371 ms | `ccache`: 143 ms · `sccache`: 152 ms | **154 ms** (2.4x) | **1.1 ms** (323x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 103 ms | 237 ms | `sccache`: 208 ms | **137 ms** (1.7x) | **1.9 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4957 ms | 4869 ms | 4957 ms | Gradle `--build-cache`: 4603 ms | — | **1.2 ms** (3998x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 794 ms | 157 ms | 649 ms | `ccache`: 260 ms · `sccache`: 268 ms | **292 ms** (2.2x) | **2.5 ms** (263x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 397 ms | 141 ms | 377 ms | `sccache`: 476 ms | **273 ms** (1.38x) | **2.4 ms** (158x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4294 ms | 3926 ms | 4294 ms | Gradle `--build-cache`: 3221 ms | — | **2.6 ms** (1671x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2163 ms | 285 ms | 2114 ms | `ccache`: 403 ms · `sccache`: 1469 ms | **456 ms** (4.6x) | **12.6 ms** (168x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 565 ms | 248 ms | 545 ms | `sccache`: 792 ms | **414 ms** (1.32x) | **7.9 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8336 ms | 8071 ms | 8336 ms | Gradle `--build-cache`: 7596 ms | — | **12.5 ms** (668x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **112**.
