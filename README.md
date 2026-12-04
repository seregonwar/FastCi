# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`dbb92b6`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,604** (26x) | **17,389** (18x) | **1,050** (1.9x) MB/s | 377 MB/s | 217.6 -> **69.2 us** (3.1x) | 92.4 -> **9.4 ms** (**9.8x**) | 1x | 28.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,630** (25x) | **7,976** (8.0x) | **736** (1.21x) MB/s | 291 MB/s | 242.9 -> **73.9 us** (3.3x) | 150.6 -> **13.5 ms** (**11x**) | 1x | 60.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,567** (21x) | **56,241** (15x) | **1,481** (2.0x) MB/s | 2,627 MB/s | 55.8 -> **26.3 us** (2.1x) | 11.7 -> **1.5 ms** (**7.8x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,328** (49x) | **12,742** (4.0x) | **878** (1.25x) MB/s | 2,418 MB/s | 73.6 -> **29.2 us** (2.5x) | 14.1 -> **2.0 ms** (**7.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,194** (22x) | **14,019** (5.3x) | **1,134** (1.7x) MB/s | 1,089 MB/s | 83.6 -> **38.6 us** (2.2x) | 30.8 -> **4.7 ms** (**6.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,096** (21x) | **41,408** (12x) | **1,457** (2.0x) MB/s | 596 MB/s | 106.7 -> **55.3 us** (1.9x) | 416.2 -> **29.3 ms** (**14x**) | 2x | 5.7 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,096 MB/s**, SSE2 `find_byte` **41,408 MB/s**, statcache **106.7 -> 55.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **416.2 ms** to **29.3 ms** (**14.2x faster**, saving **774.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 523 ms | 292 ms | 482 ms | `ccache`: 131 ms · `sccache`: 145 ms | **161 ms** (3.0x) | **3.5 ms** (137x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 185 ms | 66 ms | 180 ms | `sccache`: 160 ms | **118 ms** (1.5x) | **4.5 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4916 ms | 4728 ms | 4916 ms | Gradle `--build-cache`: 4242 ms | — | **3.2 ms** (1551x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 398 ms | 143 ms | 389 ms | `ccache`: 142 ms · `sccache`: 160 ms | **184 ms** (2.1x) | **5.1 ms** (77x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 111 ms | 245 ms | `sccache`: 208 ms | **162 ms** (1.5x) | **4.8 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4886 ms | 4894 ms | 4886 ms | Gradle `--build-cache`: 4915 ms | — | **4.7 ms** (1046x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 339 ms | 97 ms | 336 ms | `ccache`: 102 ms · `sccache`: 115 ms | **92 ms** (3.7x) | **0.9 ms** (391x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 49 ms | 136 ms | `sccache`: 118 ms | **75 ms** (1.8x) | **1.6 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3743 ms | 3925 ms | 3743 ms | Gradle `--build-cache`: 3535 ms | — | **0.8 ms** (4738x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 361 ms | 132 ms | 354 ms | `ccache`: 128 ms · `sccache`: 141 ms | **123 ms** (2.9x) | **1.2 ms** (302x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 213 ms | 97 ms | 212 ms | `sccache`: 183 ms | **127 ms** (1.7x) | **1.8 ms** (121x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4838 ms | 4642 ms | 4838 ms | Gradle `--build-cache`: 4366 ms | — | **1.2 ms** (4171x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 703 ms | 160 ms | 745 ms | `ccache`: 283 ms · `sccache`: 254 ms | **316 ms** (2.4x) | **2.3 ms** (320x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 460 ms | 175 ms | 443 ms | `sccache`: 508 ms | **331 ms** (1.34x) | **2.9 ms** (155x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4526 ms | 4078 ms | 4526 ms | Gradle `--build-cache`: 3959 ms | — | **3.7 ms** (1213x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1687 ms | 230 ms | 1640 ms | `ccache`: 297 ms · `sccache`: 1114 ms | **263 ms** (6.2x) | **6.4 ms** (256x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 408 ms | 190 ms | 411 ms | `sccache`: 607 ms | **317 ms** (1.30x) | **6.5 ms** (63x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6178 ms | 5966 ms | 6178 ms | Gradle `--build-cache`: 5671 ms | — | **10.7 ms** (578x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **134**.
