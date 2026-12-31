# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c46026e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,564** (27x) | **15,429** (16x) | **1,018** (1.9x) MB/s | 361 MB/s | 99.4 -> **13.1 us** (7.6x) | 94.6 -> **7.7 ms** (**12x**) | 1x | 19.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,370** (24x) | **7,863** (8.0x) | **736** (1.19x) MB/s | 292 MB/s | 102.4 -> **15.4 us** (6.7x) | 174.9 -> **10.8 ms** (**16x**) | 1x | 39.8 MiB |
| **Linux x64 (GCC)** | ASM | **7,862** (21x) | **42,502** (18x) | **1,248** (2.1x) MB/s | 1,857 MB/s | 46.9 -> **9.4 us** (5.0x) | 18.5 -> **2.8 ms** (**6.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,691** (52x) | **16,719** (5.5x) | **1,012** (1.27x) MB/s | 3,024 MB/s | 42.6 -> **6.3 us** (6.7x) | 10.2 -> **1.2 ms** (**8.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,684** (17x) | **12,220** (5.8x) | **811** (1.22x) MB/s | 733 MB/s | 66.1 -> **19.3 us** (3.4x) | 50.9 -> **7.8 ms** (**6.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,260** (21x) | **67,644** (16x) | **1,488** (3.1x) MB/s | 780 MB/s | 62.1 -> **16.3 us** (3.8x) | 298.9 -> **23.4 ms** (**13x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 21.8x -> 16.7x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,260 MB/s**, SSE2 `find_byte` **67,644 MB/s**, statcache **62.1 -> 16.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **298.9 ms** to **23.4 ms** (**12.8x faster**, saving **550.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 634 ms | 142 ms | 494 ms | `ccache`: 142 ms · `sccache`: 156 ms | **167 ms** (3.0x) | **3.6 ms** (136x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 198 ms | 71 ms | 194 ms | `sccache`: 178 ms | **72 ms** (2.7x) | **4.2 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5436 ms | 4784 ms | 5436 ms | Gradle `--build-cache`: 4804 ms | — | **2.8 ms** (1928x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 455 ms | 151 ms | 409 ms | `ccache`: 151 ms · `sccache`: 162 ms | **190 ms** (2.2x) | **4.1 ms** (99x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 259 ms | 119 ms | 269 ms | `sccache`: 230 ms | **86 ms** (3.1x) | **5.2 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5808 ms | 5620 ms | 5808 ms | Gradle `--build-cache`: 5205 ms | — | **4.3 ms** (1345x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 554 ms | 163 ms | 553 ms | `ccache`: 167 ms · `sccache`: 183 ms | **152 ms** (3.6x) | **1.4 ms** (382x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 203 ms | 79 ms | 210 ms | `sccache`: 187 ms | **56 ms** (3.8x) | **2.4 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5562 ms | 5431 ms | 5562 ms | Gradle `--build-cache`: 5093 ms | — | **1.6 ms** (3371x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 238 ms | 82 ms | 244 ms | `ccache`: 93 ms · `sccache`: 91 ms | **74 ms** (3.3x) | **0.8 ms** (297x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 153 ms | 70 ms | 150 ms | `sccache`: 132 ms | **31 ms** (4.8x) | **1.2 ms** (121x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2562 ms | 2525 ms | 2562 ms | Gradle `--build-cache`: 2339 ms | — | **0.8 ms** (3162x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 796 ms | 184 ms | 989 ms | `ccache`: 347 ms · `sccache`: 374 ms | **213 ms** (4.6x) | **2.6 ms** (379x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 652 ms | 200 ms | 440 ms | `sccache`: 506 ms | **192 ms** (2.3x) | **5.3 ms** (83x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5384 ms | 6283 ms | 5384 ms | Gradle `--build-cache`: 4137 ms | — | **5.5 ms** (974x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1320 ms | 192 ms | 1274 ms | `ccache`: 252 ms · `sccache`: 587 ms | **184 ms** (6.9x) | **4.3 ms** (294x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 379 ms | 162 ms | 368 ms | `sccache`: 421 ms | **142 ms** (2.6x) | **4.3 ms** (86x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4582 ms | 4332 ms | 4582 ms | Gradle `--build-cache`: 4068 ms | — | **7.3 ms** (629x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **186**.
