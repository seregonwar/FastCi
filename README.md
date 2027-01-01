# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2a2caef`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,371** (26x) | **24,124** (18x) | **1,421** (1.9x) MB/s | 550 MB/s | 72.3 -> **9.6 us** (7.5x) | 78.5 -> **3.7 ms** (**21x**) | 1x | 16.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,126** (24x) | **7,784** (7.9x) | **736** (1.20x) MB/s | 278 MB/s | 101.8 -> **16.0 us** (6.4x) | 160.2 -> **12.2 ms** (**13x**) | 1x | 60.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,779** (21x) | **50,279** (15x) | **1,353** (2.0x) MB/s | 2,274 MB/s | 37.6 -> **5.4 us** (6.9x) | 17.7 -> **1.7 ms** (**10x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,721** (52x) | **16,687** (5.5x) | **1,010** (1.26x) MB/s | 2,928 MB/s | 44.0 -> **6.3 us** (6.9x) | 10.3 -> **1.2 ms** (**8.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,063** (22x) | **15,957** (5.9x) | **1,034** (1.8x) MB/s | 781 MB/s | 133.3 -> **20.4 us** (6.5x) | 62.3 -> **9.0 ms** (**7.0x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,825** (21x) | **38,822** (13x) | **1,149** (1.9x) MB/s | 526 MB/s | 78.3 -> **20.1 us** (3.9x) | 446.4 -> **28.2 ms** (**16x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,825 MB/s**, SSE2 `find_byte` **38,822 MB/s**, statcache **78.3 -> 20.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **446.4 ms** to **28.2 ms** (**15.8x faster**, saving **836.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 337 ms | 92 ms | 319 ms | `ccache`: 92 ms · `sccache`: 104 ms | **96 ms** (3.3x) | **2.9 ms** (109x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 136 ms | 46 ms | 125 ms | `sccache`: 107 ms | **47 ms** (2.7x) | **4.0 ms** (31x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3727 ms | 3505 ms | 3727 ms | Gradle `--build-cache`: 3358 ms | — | **3.0 ms** (1242x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 410 ms | 153 ms | 419 ms | `ccache`: 143 ms · `sccache`: 164 ms | **175 ms** (2.4x) | **5.2 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 257 ms | 117 ms | 261 ms | `sccache`: 235 ms | **87 ms** (3.0x) | **6.3 ms** (41x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 6005 ms | 5708 ms | 6005 ms | Gradle `--build-cache`: 5446 ms | — | **4.9 ms** (1228x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 418 ms | 116 ms | 427 ms | `ccache`: 390 ms · `sccache`: 133 ms | **97 ms** (4.4x) | **1.1 ms** (372x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 165 ms | 60 ms | 167 ms | `sccache`: 144 ms | **44 ms** (3.8x) | **1.9 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4777 ms | 4562 ms | 4777 ms | Gradle `--build-cache`: 4167 ms | — | **1.0 ms** (4875x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 243 ms | 85 ms | 244 ms | `ccache`: 83 ms · `sccache`: 92 ms | **66 ms** (3.7x) | **0.9 ms** (275x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 158 ms | 73 ms | 157 ms | `sccache`: 139 ms | **34 ms** (4.6x) | **1.3 ms** (123x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2732 ms | 2667 ms | 2732 ms | Gradle `--build-cache`: 2465 ms | — | **0.9 ms** (3104x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 861 ms | 224 ms | 783 ms | `ccache`: 335 ms · `sccache`: 301 ms | **177 ms** (4.4x) | **3.1 ms** (251x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 504 ms | 229 ms | 505 ms | `sccache`: 496 ms | **187 ms** (2.7x) | **4.1 ms** (122x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5618 ms | 4643 ms | 5618 ms | Gradle `--build-cache`: 4773 ms | — | **2.7 ms** (2073x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1793 ms | 223 ms | 1764 ms | `ccache`: 295 ms · `sccache`: 791 ms | **282 ms** (6.3x) | **3.9 ms** (458x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 440 ms | 199 ms | 437 ms | `sccache`: 552 ms | **173 ms** (2.5x) | **3.8 ms** (116x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7131 ms | 7043 ms | 7131 ms | Gradle `--build-cache`: 6586 ms | — | **5.0 ms** (1421x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **223**.
