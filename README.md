# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8358cc3`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,514** (26x) | **23,347** (19x) | **1,287** (1.8x) MB/s | 491 MB/s | 68.0 -> **8.7 us** (7.8x) | 60.6 -> **5.2 ms** (**12x**) | 1x | 20.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,410** (24x) | **7,749** (7.7x) | **735** (1.21x) MB/s | 319 MB/s | 91.2 -> **13.6 us** (6.7x) | 145.3 -> **11.1 ms** (**13x**) | 1x | 54.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,713** (21x) | **43,081** (15x) | **1,182** (2.0x) MB/s | 2,333 MB/s | 42.7 -> **6.3 us** (6.8x) | 18.1 -> **1.8 ms** (**10x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,834** (48x) | **12,589** (4.1x) | **879** (1.24x) MB/s | 2,511 MB/s | 51.7 -> **8.2 us** (6.3x) | 15.1 -> **1.9 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,251** (22x) | **5,676** (3.7x) | **998** (1.6x) MB/s | 888 MB/s | 55.4 -> **12.4 us** (4.5x) | 46.0 -> **5.4 ms** (**8.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,035** (21x) | **31,250** (11x) | **1,212** (2.1x) MB/s | 472 MB/s | 107.8 -> **34.6 us** (3.1x) | 540.3 -> **41.1 ms** (**13x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 3.3ms -> 5.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,035 MB/s**, SSE2 `find_byte` **31,250 MB/s**, statcache **107.8 -> 34.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **540.3 ms** to **41.1 ms** (**13.2x faster**, saving **998.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 478 ms | 100 ms | 350 ms | `ccache`: 104 ms · `sccache`: 119 ms | **122 ms** (2.9x) | **2.2 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 150 ms | 53 ms | 144 ms | `sccache`: 129 ms | **55 ms** (2.6x) | **3.5 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3909 ms | 4058 ms | 3909 ms | Gradle `--build-cache`: 3635 ms | — | **2.4 ms** (1656x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 379 ms | 140 ms | 372 ms | `ccache`: 133 ms · `sccache`: 200 ms | **171 ms** (2.2x) | **4.0 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 106 ms | 238 ms | `sccache`: 213 ms | **79 ms** (3.0x) | **4.9 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5007 ms | 4970 ms | 5007 ms | Gradle `--build-cache`: 4690 ms | — | **4.2 ms** (1178x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 466 ms | 122 ms | 470 ms | `ccache`: 127 ms · `sccache`: 143 ms | **116 ms** (4.0x) | **1.1 ms** (435x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 61 ms | 171 ms | `sccache`: 146 ms | **43 ms** (4.0x) | **2.2 ms** (78x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4773 ms | 4942 ms | 4773 ms | Gradle `--build-cache`: 4329 ms | — | **1.2 ms** (3880x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 368 ms | 136 ms | 367 ms | `ccache`: 130 ms · `sccache`: 152 ms | **125 ms** (2.9x) | **1.2 ms** (314x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 104 ms | 233 ms | `sccache`: 207 ms | **48 ms** (4.8x) | **1.7 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4957 ms | 4987 ms | 4957 ms | Gradle `--build-cache`: 4586 ms | — | **1.1 ms** (4310x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 845 ms | 225 ms | 826 ms | `ccache`: 355 ms · `sccache`: 336 ms | **329 ms** (2.5x) | **2.1 ms** (388x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 779 ms | 230 ms | 638 ms | `sccache`: 561 ms | **230 ms** (2.8x) | **4.4 ms** (145x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7290 ms | 9352 ms | 7290 ms | Gradle `--build-cache`: 5180 ms | — | **6.3 ms** (1148x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2326 ms | 292 ms | 2279 ms | `ccache`: 426 ms · `sccache`: 1038 ms | **362 ms** (6.3x) | **9.2 ms** (246x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 557 ms | 244 ms | 545 ms | `sccache`: 691 ms | **238 ms** (2.3x) | **9.5 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8420 ms | 8302 ms | 8420 ms | Gradle `--build-cache`: 7803 ms | — | **17.9 ms** (471x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **166**.
