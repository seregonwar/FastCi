# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`36bb601`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,474** (23x) | **17,052** (16x) | **1,047** (1.7x) MB/s | 395 MB/s | 92.2 -> **13.4 us** (6.9x) | 80.1 -> **6.4 ms** (**13x**) | 1x | 17.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,222** (38x) | **12,061** (8.2x) | **938** (1.18x) MB/s | 458 MB/s | 75.8 -> **11.4 us** (6.6x) | 109.0 -> **8.7 ms** (**12x**) | 1x | 52.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,519** (21x) | **64,115** (18x) | **1,462** (2.0x) MB/s | 2,676 MB/s | 34.9 -> **4.8 us** (7.3x) | 10.5 -> **1.4 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,686** (52x) | **16,538** (5.5x) | **1,011** (1.26x) MB/s | 2,872 MB/s | 42.9 -> **6.4 us** (6.8x) | 10.6 -> **1.2 ms** (**8.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,264** (22x) | **16,349** (6.1x) | **1,198** (1.7x) MB/s | 710 MB/s | 59.0 -> **11.9 us** (4.9x) | 41.4 -> **8.1 ms** (**5.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,520** (19x) | **29,674** (19x) | **1,196** (1.9x) MB/s | 472 MB/s | 95.3 -> **29.0 us** (3.3x) | 401.5 -> **39.0 ms** (**10x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 4.7ms -> 6.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.0ms -> 39.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,520 MB/s**, SSE2 `find_byte` **29,674 MB/s**, statcache **95.3 -> 29.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **401.5 ms** to **39.0 ms** (**10.3x faster**, saving **725.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 530 ms | 140 ms | 528 ms | `ccache`: 141 ms · `sccache`: 156 ms | **167 ms** (3.2x) | **2.8 ms** (186x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 185 ms | 66 ms | 185 ms | `sccache`: 167 ms | **116 ms** (1.6x) | **4.1 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5665 ms | 5048 ms | 5665 ms | Gradle `--build-cache`: 4715 ms | — | **2.8 ms** (2038x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 286 ms | 83 ms | 282 ms | `ccache`: 78 ms · `sccache`: 90 ms | **234 ms** (1.21x) | **2.6 ms** (108x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 150 ms | 69 ms | 148 ms | `sccache`: 135 ms | **110 ms** (1.35x) | **3.5 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2553 ms | 2575 ms | 2553 ms | Gradle `--build-cache`: 2396 ms | — | **2.5 ms** (1013x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 344 ms | 96 ms | 339 ms | `ccache`: 109 ms · `sccache`: 106 ms | **86 ms** (4.0x) | **0.8 ms** (409x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 139 ms | 47 ms | 132 ms | `sccache`: 109 ms | **65 ms** (2.0x) | **1.5 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3732 ms | 3819 ms | 3732 ms | Gradle `--build-cache`: 3562 ms | — | **0.8 ms** (4784x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 271 ms | 93 ms | 263 ms | `ccache`: 89 ms · `sccache`: 100 ms | **86 ms** (3.1x) | **0.9 ms** (299x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 171 ms | 80 ms | 173 ms | `sccache`: 159 ms | **100 ms** (1.7x) | **1.3 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2899 ms | 2840 ms | 2899 ms | Gradle `--build-cache`: 2701 ms | — | **0.9 ms** (3221x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 861 ms | 219 ms | 903 ms | `ccache`: 400 ms · `sccache`: 346 ms | **243 ms** (3.7x) | **2.0 ms** (445x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 459 ms | 195 ms | 410 ms | `sccache`: 475 ms | **417 ms** (0.98x) | **4.2 ms** (98x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4990 ms | 4564 ms | 4990 ms | Gradle `--build-cache`: 4911 ms | — | **3.0 ms** (1642x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2158 ms | 289 ms | 2174 ms | `ccache`: 383 ms · `sccache`: 1423 ms | **332 ms** (6.5x) | **8.1 ms** (268x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 532 ms | 229 ms | 503 ms | `sccache`: 735 ms | **389 ms** (1.29x) | **7.8 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8205 ms | 7761 ms | 8205 ms | Gradle `--build-cache`: 7255 ms | — | **12.9 ms** (635x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **152**.
