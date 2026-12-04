# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b8cf0c4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,496** (26x) | **22,328** (18x) | **1,318** (1.9x) MB/s | 487 MB/s | 67.8 -> **9.4 us** (7.2x) | 56.8 -> **5.4 ms** (**11x**) | 1x | 23.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,308** (38x) | **12,115** (8.2x) | **937** (1.17x) MB/s | 466 MB/s | 75.7 -> **11.4 us** (6.7x) | 92.7 -> **7.5 ms** (**12x**) | 1x | 45.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,445** (21x) | **61,385** (17x) | **1,478** (2.0x) MB/s | 2,649 MB/s | 33.5 -> **4.8 us** (6.9x) | 10.8 -> **1.4 ms** (**7.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,346** (47x) | **12,567** (4.0x) | **878** (1.25x) MB/s | 2,406 MB/s | 52.0 -> **8.5 us** (6.1x) | 17.1 -> **2.1 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,845** (22x) | **16,667** (6.0x) | **877** (1.40x) MB/s | 577 MB/s | 77.3 -> **21.7 us** (3.6x) | 62.1 -> **11.5 ms** (**5.4x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,074** (21x) | **42,313** (24x) | **1,462** (2.0x) MB/s | 613 MB/s | 72.7 -> **21.9 us** (3.3x) | 548.1 -> **25.3 ms** (**22x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,074 MB/s**, SSE2 `find_byte` **42,313 MB/s**, statcache **72.7 -> 21.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **548.1 ms** to **25.3 ms** (**21.7x faster**, saving **1045.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 648 ms | 100 ms | 347 ms | `ccache`: 100 ms · `sccache`: 114 ms | **114 ms** (3.0x) | **2.2 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 49 ms | 138 ms | `sccache`: 115 ms | **87 ms** (1.6x) | **3.3 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3902 ms | 3732 ms | 3902 ms | Gradle `--build-cache`: 3401 ms | — | **2.3 ms** (1696x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 233 ms | 77 ms | 232 ms | `ccache`: 74 ms · `sccache`: 86 ms | **97 ms** (2.4x) | **3.3 ms** (70x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 142 ms | 66 ms | 140 ms | `sccache`: 125 ms | **105 ms** (1.33x) | **3.2 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2519 ms | 2437 ms | 2519 ms | Gradle `--build-cache`: 2267 ms | — | **3.3 ms** (768x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 113 ms | 376 ms | `ccache`: 111 ms · `sccache`: 128 ms | **105 ms** (3.6x) | **0.9 ms** (437x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 163 ms | 59 ms | 158 ms | `sccache`: 126 ms | **74 ms** (2.1x) | **1.6 ms** (100x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4391 ms | 4135 ms | 4391 ms | Gradle `--build-cache`: 3962 ms | — | **0.8 ms** (5290x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 644 ms | 143 ms | 379 ms | `ccache`: 139 ms · `sccache`: 159 ms | **132 ms** (2.9x) | **1.3 ms** (294x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 109 ms | 241 ms | `sccache`: 217 ms | **140 ms** (1.7x) | **1.8 ms** (137x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5163 ms | 5059 ms | 5163 ms | Gradle `--build-cache`: 4674 ms | — | **1.2 ms** (4339x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1077 ms | 212 ms | 1491 ms | `ccache`: 386 ms · `sccache`: 394 ms | **284 ms** (5.2x) | **2.2 ms** (684x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 594 ms | 211 ms | 519 ms | `sccache`: 501 ms | **338 ms** (1.5x) | **4.1 ms** (125x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7731 ms | 5121 ms | 7731 ms | Gradle `--build-cache`: 4321 ms | — | **4.2 ms** (1850x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1628 ms | 218 ms | 1660 ms | `ccache`: 415 ms · `sccache`: 1149 ms | **278 ms** (6.0x) | **6.3 ms** (261x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 419 ms | 186 ms | 438 ms | `sccache`: 602 ms | **310 ms** (1.41x) | **7.6 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5948 ms | 5953 ms | 5948 ms | Gradle `--build-cache`: 5505 ms | — | **10.8 ms** (552x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **155**.
