# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8dcbb52`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,416** (26x) | **23,094** (19x) | **1,298** (1.8x) MB/s | 496 MB/s | 88.4 -> **0.9 us** (97x) | 72.2 -> **6.1 ms** (**12x**) | 1x | 20.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,076** (24x) | **7,938** (7.9x) | **739** (1.22x) MB/s | 297 MB/s | 158.2 -> **1.4 us** (114x) | 161.8 -> **11.6 ms** (**14x**) | 1x | 48.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,880** (20x) | **46,462** (14x) | **1,542** (2.1x) MB/s | 2,221 MB/s | 34.5 -> **1.2 us** (29x) | 27.6 -> **2.0 ms** (**13x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,559** (47x) | **12,500** (4.2x) | **878** (1.25x) MB/s | 2,393 MB/s | 44.5 -> **0.7 us** (66x) | 20.6 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,768** (23x) | **13,086** (5.5x) | **909** (1.28x) MB/s | 974 MB/s | 51.6 -> **1.4 us** (36x) | 70.0 -> **7.5 ms** (**9.3x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,568** (21x) | **38,848** (17x) | **1,283** (3.1x) MB/s | 603 MB/s | 60.9 -> **3.3 us** (19x) | 353.8 -> **21.3 ms** (**17x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.4ms -> 7.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,568 MB/s**, SSE2 `find_byte` **38,848 MB/s**, statcache **60.9 -> 3.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **353.8 ms** to **21.3 ms** (**16.6x faster**, saving **665.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 565 ms | 109 ms | 362 ms | `ccache`: 107 ms | **120 ms** (3.0x) | **1.6 ms** (224x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 151 ms | 55 ms | 147 ms | `sccache`: n/a | **62 ms** (2.4x) | **3.1 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4229 ms | 3799 ms | 4229 ms | Gradle `--build-cache`: 3313 ms | — | **2.0 ms** (2157x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 383 ms | 144 ms | 446 ms | `ccache`: 140 ms | **163 ms** (2.7x) | **3.3 ms** (136x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 107 ms | 234 ms | `sccache`: n/a | **77 ms** (3.1x) | **5.8 ms** (41x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5117 ms | 5063 ms | 5117 ms | Gradle `--build-cache`: 4674 ms | — | **4.4 ms** (1158x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 503 ms | 155 ms | 462 ms | `ccache`: 154 ms | **141 ms** (3.3x) | **1.0 ms** (477x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 189 ms | 72 ms | 189 ms | `sccache`: 177 ms | **56 ms** (3.4x) | **2.1 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4862 ms | 4709 ms | 4862 ms | Gradle `--build-cache`: 4330 ms | — | **1.4 ms** (3549x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 418 ms | 153 ms | 839 ms | `ccache`: 143 ms | **126 ms** (6.7x) | **0.9 ms** (922x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 105 ms | 235 ms | `sccache`: 208 ms | **55 ms** (4.3x) | **1.7 ms** (135x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5142 ms | 5163 ms | 5142 ms | Gradle `--build-cache`: 4649 ms | — | **1.1 ms** (4761x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 809 ms | 224 ms | 921 ms | `ccache`: 332 ms | **308 ms** (3.0x) | **2.5 ms** (374x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 785 ms | 226 ms | 540 ms | `sccache`: 628 ms | **211 ms** (2.6x) | **2.5 ms** (213x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6845 ms | 6450 ms | 6845 ms | Gradle `--build-cache`: 5833 ms | — | **4.5 ms** (1531x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1610 ms | 276 ms | 1625 ms | `ccache`: 318 ms | **268 ms** (6.1x) | **4.8 ms** (340x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 408 ms | 185 ms | 412 ms | `sccache`: n/a | **172 ms** (2.4x) | **5.5 ms** (76x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5939 ms | 5756 ms | 5939 ms | Gradle `--build-cache`: 5147 ms | — | **7.7 ms** (768x) |

Total archived runs in [`history.json`](history.json): **18**.
