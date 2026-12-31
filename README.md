# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`aa24cd5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **11,027** (21x) | **32,653** (15x) | **1,404** (3.0x) MB/s | 680 MB/s | 67.3 -> **12.6 us** (5.3x) | 69.0 -> **5.2 ms** (**13x**) | 1x | 22.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,357** (24x) | **7,919** (7.9x) | **737** (1.23x) MB/s | 300 MB/s | 109.4 -> **13.4 us** (8.1x) | 141.9 -> **11.3 ms** (**13x**) | 1x | 55.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,907** (21x) | **40,693** (14x) | **1,271** (2.1x) MB/s | 1,864 MB/s | 47.1 -> **9.6 us** (4.9x) | 18.7 -> **2.8 ms** (**6.7x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,630** (47x) | **12,589** (4.1x) | **873** (1.24x) MB/s | 2,353 MB/s | 52.6 -> **8.5 us** (6.2x) | 19.7 -> **2.1 ms** (**9.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,634** (21x) | **12,170** (7.4x) | **1,190** (1.5x) MB/s | 1,189 MB/s | 60.0 -> **14.3 us** (4.2x) | 42.1 -> **9.3 ms** (**4.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,717** (18x) | **42,689** (13x) | **1,225** (2.0x) MB/s | 499 MB/s | 79.9 -> **19.1 us** (4.2x) | 427.2 -> **36.5 ms** (**12x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.7x
- Linux x64 (GCC): 12-job warm DAG shifted 2.1ms -> 2.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,717 MB/s**, SSE2 `find_byte` **42,689 MB/s**, statcache **79.9 -> 19.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **427.2 ms** to **36.5 ms** (**11.7x faster**, saving **781.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 416 ms | 128 ms | 380 ms | `ccache`: 131 ms · `sccache`: 182 ms | **149 ms** (2.6x) | **2.7 ms** (140x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 170 ms | 64 ms | 173 ms | `sccache`: 168 ms | **75 ms** (2.3x) | **3.2 ms** (55x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3964 ms | 3755 ms | 3964 ms | Gradle `--build-cache`: 3344 ms | — | **2.7 ms** (1485x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 425 ms | 140 ms | 378 ms | `ccache`: 135 ms · `sccache`: 152 ms | **167 ms** (2.3x) | **4.0 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 240 ms | 106 ms | 239 ms | `sccache`: 212 ms | **76 ms** (3.1x) | **4.4 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5128 ms | 4952 ms | 5128 ms | Gradle `--build-cache`: 4689 ms | — | **3.9 ms** (1311x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 561 ms | 160 ms | 559 ms | `ccache`: 162 ms · `sccache`: 182 ms | **153 ms** (3.7x) | **1.4 ms** (397x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 198 ms | 75 ms | 203 ms | `sccache`: 185 ms | **54 ms** (3.7x) | **2.3 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5480 ms | 5442 ms | 5480 ms | Gradle `--build-cache`: 4960 ms | — | **1.6 ms** (3342x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 399 ms | 141 ms | 376 ms | `ccache`: 134 ms · `sccache`: 161 ms | **135 ms** (2.8x) | **1.3 ms** (281x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 246 ms | 113 ms | 252 ms | `sccache`: 220 ms | **53 ms** (4.8x) | **1.9 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5492 ms | 5348 ms | 5492 ms | Gradle `--build-cache`: 5067 ms | — | **1.2 ms** (4539x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1129 ms | 199 ms | 845 ms | `ccache`: 315 ms · `sccache`: 318 ms | **252 ms** (3.3x) | **2.5 ms** (345x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 514 ms | 201 ms | 463 ms | `sccache`: 461 ms | **191 ms** (2.4x) | **3.1 ms** (151x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5474 ms | 4728 ms | 5474 ms | Gradle `--build-cache`: 4496 ms | — | **2.9 ms** (1862x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1738 ms | 254 ms | 1830 ms | `ccache`: 322 ms · `sccache`: 811 ms | **304 ms** (6.0x) | **6.3 ms** (291x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 448 ms | 206 ms | 453 ms | `sccache`: 599 ms | **202 ms** (2.2x) | **6.2 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8154 ms | 8458 ms | 8154 ms | Gradle `--build-cache`: 6626 ms | — | **426.9 ms** (19x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **181**.
