# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6f5c8a9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,525** (26x) | **23,531** (19x) | **1,306** (1.8x) MB/s | 488 MB/s | 70.5 -> **9.1 us** (7.7x) | 54.9 -> **5.2 ms** (**11x**) | 1x | 19.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,233** (24x) | **7,945** (7.9x) | **735** (1.17x) MB/s | 258 MB/s | 109.7 -> **16.0 us** (6.9x) | 164.2 -> **15.8 ms** (**10x**) | 1x | 59.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,877** (21x) | **39,150** (14x) | **1,282** (2.2x) MB/s | 1,839 MB/s | 46.8 -> **9.6 us** (4.9x) | 20.4 -> **2.9 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,201** (46x) | **12,545** (4.2x) | **874** (1.24x) MB/s | 2,411 MB/s | 52.4 -> **8.2 us** (6.4x) | 15.8 -> **2.1 ms** (**7.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,407** (21x) | **16,151** (6.0x) | **1,210** (1.6x) MB/s | 1,190 MB/s | 54.9 -> **11.7 us** (4.7x) | 28.5 -> **4.7 ms** (**6.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,958** (21x) | **33,103** (12x) | **1,215** (2.0x) MB/s | 446 MB/s | 109.2 -> **35.1 us** (3.1x) | 436.4 -> **47.2 ms** (**9.2x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 32.9ms -> 47.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,958 MB/s**, SSE2 `find_byte` **33,103 MB/s**, statcache **109.2 -> 35.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **436.4 ms** to **47.2 ms** (**9.2x faster**, saving **778.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 699 ms | 99 ms | 343 ms | `ccache`: 110 ms · `sccache`: 113 ms | **109 ms** (3.1x) | **3.1 ms** (110x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 54 ms | 160 ms | `sccache`: 119 ms | **49 ms** (3.3x) | **4.2 ms** (38x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4015 ms | 3924 ms | 4015 ms | Gradle `--build-cache`: 3446 ms | — | **2.8 ms** (1429x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 457 ms | 160 ms | 431 ms | `ccache`: 151 ms · `sccache`: 184 ms | **195 ms** (2.2x) | **5.7 ms** (76x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 282 ms | 129 ms | 285 ms | `sccache`: 242 ms | **94 ms** (3.0x) | **6.2 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5656 ms | 5796 ms | 5656 ms | Gradle `--build-cache`: 5245 ms | — | **6.1 ms** (926x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 572 ms | 164 ms | 567 ms | `ccache`: 175 ms · `sccache`: 192 ms | **141 ms** (4.0x) | **1.5 ms** (373x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 207 ms | 78 ms | 207 ms | `sccache`: 195 ms | **59 ms** (3.5x) | **2.4 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5850 ms | 5514 ms | 5850 ms | Gradle `--build-cache`: 5656 ms | — | **1.8 ms** (3250x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 367 ms | 138 ms | 375 ms | `ccache`: 135 ms · `sccache`: 153 ms | **111 ms** (3.4x) | **1.3 ms** (295x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 237 ms | 105 ms | 237 ms | `sccache`: 213 ms | **51 ms** (4.7x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5012 ms | 4891 ms | 5012 ms | Gradle `--build-cache`: 4625 ms | — | **1.2 ms** (4212x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 560 ms | 129 ms | 589 ms | `ccache`: 239 ms · `sccache`: 186 ms | **125 ms** (4.7x) | **1.8 ms** (337x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 360 ms | 132 ms | 336 ms | `sccache`: 316 ms | **124 ms** (2.7x) | **2.3 ms** (144x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2877 ms | 2813 ms | 2877 ms | Gradle `--build-cache`: 3656 ms | — | **2.8 ms** (1024x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2098 ms | 243 ms | 2104 ms | `ccache`: 336 ms · `sccache`: 1089 ms | **304 ms** (6.9x) | **5.4 ms** (392x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 479 ms | 208 ms | 485 ms | `sccache`: 634 ms | **198 ms** (2.4x) | **4.9 ms** (99x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8172 ms | 7730 ms | 8172 ms | Gradle `--build-cache`: 7373 ms | — | **7.4 ms** (1106x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **215**.
