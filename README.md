# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`7f82934`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,459** (23x) | **14,462** (13x) | **1,051** (1.7x) MB/s | 347 MB/s | 90.9 -> **13.6 us** (6.7x) | 100.8 -> **10.0 ms** (**10x**) | 1x | 29.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,361** (24x) | **8,122** (8.2x) | **740** (1.24x) MB/s | 309 MB/s | 107.4 -> **14.5 us** (7.4x) | 141.9 -> **11.6 ms** (**12x**) | 1x | 61.5 MiB |
| **Linux x64 (GCC)** | ASM | **8,950** (21x) | **46,144** (13x) | **1,532** (2.1x) MB/s | 2,344 MB/s | 42.3 -> **9.0 us** (4.7x) | 16.4 -> **2.3 ms** (**7.1x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,921** (53x) | **16,811** (5.5x) | **1,010** (1.26x) MB/s | 3,120 MB/s | 42.6 -> **6.3 us** (6.7x) | 9.9 -> **1.2 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,634** (21x) | **11,811** (5.1x) | **1,149** (1.9x) MB/s | 989 MB/s | 52.0 -> **12.5 us** (4.2x) | 38.2 -> **7.2 ms** (**5.3x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,010** (21x) | **38,412** (11x) | **1,464** (2.0x) MB/s | 569 MB/s | 75.6 -> **22.2 us** (3.4x) | 461.1 -> **30.5 ms** (**15x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.4ms -> 7.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,010 MB/s**, SSE2 `find_byte` **38,412 MB/s**, statcache **75.6 -> 22.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **461.1 ms** to **30.5 ms** (**15.1x faster**, saving **861.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 771 ms | 153 ms | 556 ms | `ccache`: 151 ms · `sccache`: 171 ms | **175 ms** (3.2x) | **4.4 ms** (126x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 228 ms | 79 ms | 247 ms | `sccache`: 197 ms | **86 ms** (2.9x) | **6.0 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 6377 ms | 6115 ms | 6377 ms | Gradle `--build-cache`: 5779 ms | — | **3.9 ms** (1639x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 378 ms | 138 ms | 378 ms | `ccache`: 134 ms · `sccache`: 150 ms | **159 ms** (2.4x) | **4.8 ms** (78x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 101 ms | 229 ms | `sccache`: 205 ms | **78 ms** (2.9x) | **5.5 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4778 ms | 4686 ms | 4778 ms | Gradle `--build-cache`: 4325 ms | — | **4.2 ms** (1148x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 445 ms | 149 ms | 509 ms | `ccache`: 145 ms · `sccache`: 169 ms | **124 ms** (4.1x) | **1.5 ms** (344x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 185 ms | 69 ms | 182 ms | `sccache`: 171 ms | **51 ms** (3.6x) | **2.0 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4443 ms | 4435 ms | 4443 ms | Gradle `--build-cache`: 4146 ms | — | **1.5 ms** (2942x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 235 ms | 79 ms | 236 ms | `ccache`: 75 ms · `sccache`: 86 ms | **59 ms** (4.0x) | **0.9 ms** (271x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 144 ms | 67 ms | 144 ms | `sccache`: 126 ms | **30 ms** (4.7x) | **1.3 ms** (114x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2536 ms | 2406 ms | 2536 ms | Gradle `--build-cache`: 2307 ms | — | **0.8 ms** (3093x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 728 ms | 159 ms | 803 ms | `ccache`: 326 ms · `sccache`: 358 ms | **228 ms** (3.5x) | **5.2 ms** (155x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 503 ms | 217 ms | 463 ms | `sccache`: 474 ms | **196 ms** (2.4x) | **2.7 ms** (172x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5678 ms | 5184 ms | 5678 ms | Gradle `--build-cache`: 5348 ms | — | **3.4 ms** (1685x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1543 ms | 240 ms | 1589 ms | `ccache`: 287 ms · `sccache`: 758 ms | **309 ms** (5.1x) | **3.7 ms** (427x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 387 ms | 174 ms | 391 ms | `sccache`: 475 ms | **150 ms** (2.6x) | **3.4 ms** (116x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5974 ms | 5749 ms | 5974 ms | Gradle `--build-cache`: 5462 ms | — | **5.0 ms** (1185x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **229**.
