# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`42d18d7`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,554** (26x) | **23,026** (19x) | **1,306** (1.9x) MB/s | 479 MB/s | 71.0 -> **9.4 us** (7.6x) | 53.8 -> **4.9 ms** (**11x**) | 1x | 18.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,315** (24x) | **7,611** (7.6x) | **737** (1.18x) MB/s | 299 MB/s | 107.6 -> **17.1 us** (6.3x) | 134.3 -> **11.4 ms** (**12x**) | 1x | 50.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,920** (23x) | **48,965** (14x) | **1,150** (1.9x) MB/s | 2,092 MB/s | 43.8 -> **6.6 us** (6.7x) | 16.1 -> **1.7 ms** (**9.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,716** (50x) | **12,589** (4.0x) | **872** (1.24x) MB/s | 2,281 MB/s | 52.2 -> **8.2 us** (6.3x) | 15.1 -> **1.8 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,440** (27x) | **15,000** (5.7x) | **1,072** (1.6x) MB/s | 1,064 MB/s | 83.0 -> **18.1 us** (4.6x) | 48.1 -> **7.6 ms** (**6.3x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,691** (18x) | **58,939** (17x) | **1,287** (1.9x) MB/s | 543 MB/s | 73.4 -> **18.9 us** (3.9x) | 348.2 -> **30.9 ms** (**11x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,691 MB/s**, SSE2 `find_byte` **58,939 MB/s**, statcache **73.4 -> 18.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **348.2 ms** to **30.9 ms** (**11.3x faster**, saving **634.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 368 ms | 98 ms | 348 ms | `ccache`: 99 ms · `sccache`: 113 ms | **114 ms** (3.1x) | **2.2 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 140 ms | 47 ms | 130 ms | `sccache`: 115 ms | **50 ms** (2.6x) | **3.5 ms** (37x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4032 ms | 3986 ms | 4032 ms | Gradle `--build-cache`: 3583 ms | — | **2.3 ms** (1761x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 460 ms | 141 ms | 378 ms | `ccache`: 134 ms · `sccache`: 156 ms | **175 ms** (2.2x) | **3.8 ms** (98x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 107 ms | 242 ms | `sccache`: 215 ms | **80 ms** (3.0x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5297 ms | 5214 ms | 5297 ms | Gradle `--build-cache`: 4845 ms | — | **4.3 ms** (1243x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 453 ms | 119 ms | 463 ms | `ccache`: 123 ms · `sccache`: 140 ms | **117 ms** (3.9x) | **1.1 ms** (441x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 178 ms | 60 ms | 166 ms | `sccache`: 143 ms | **41 ms** (4.1x) | **2.0 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5183 ms | 4832 ms | 5183 ms | Gradle `--build-cache`: 4305 ms | — | **1.1 ms** (4799x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 431 ms | 132 ms | 348 ms | `ccache`: 122 ms · `sccache`: 141 ms | **116 ms** (3.0x) | **1.1 ms** (303x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 218 ms | 96 ms | 215 ms | `sccache`: 192 ms | **45 ms** (4.8x) | **1.7 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4596 ms | 4471 ms | 4596 ms | Gradle `--build-cache`: 4171 ms | — | **1.1 ms** (4141x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 886 ms | 232 ms | 988 ms | `ccache`: 400 ms · `sccache`: 419 ms | **399 ms** (2.5x) | **3.8 ms** (260x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 733 ms | 232 ms | 611 ms | `sccache`: 615 ms | **249 ms** (2.5x) | **12.5 ms** (49x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5040 ms | 4562 ms | 5040 ms | Gradle `--build-cache`: 5064 ms | — | **6.0 ms** (841x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1700 ms | 238 ms | 1704 ms | `ccache`: 441 ms · `sccache`: 800 ms | **276 ms** (6.2x) | **6.9 ms** (246x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 478 ms | 214 ms | 476 ms | `sccache`: 607 ms | **193 ms** (2.5x) | **5.9 ms** (81x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7299 ms | 7264 ms | 7299 ms | Gradle `--build-cache`: 6955 ms | — | **9.4 ms** (775x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **195**.
