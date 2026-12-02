# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`dbc57f1`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,494** (21x) | **32,550** (16x) | **1,344** (3.0x) MB/s | 653 MB/s | 108.2 -> **14.8 us** (7.3x) | 101.0 -> **6.7 ms** (**15x**) | 1x | 22.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,458** (25x) | **7,504** (7.5x) | **736** (1.20x) MB/s | 308 MB/s | 165.3 -> **15.3 us** (11x) | 143.0 -> **12.2 ms** (**12x**) | 1x | 55.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,915** (20x) | **46,602** (13x) | **1,534** (2.1x) MB/s | 2,285 MB/s | 44.2 -> **10.5 us** (4.2x) | 23.4 -> **2.2 ms** (**11x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,630** (47x) | **12,493** (4.0x) | **878** (1.24x) MB/s | 2,473 MB/s | 49.4 -> **6.1 us** (8.1x) | 29.6 -> **2.0 ms** (**15x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,642** (21x) | **14,286** (6.2x) | **1,222** (1.9x) MB/s | 662 MB/s | 84.8 -> **34.3 us** (2.5x) | 43.4 -> **6.8 ms** (**6.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,547** (18x) | **38,523** (14x) | **1,111** (1.9x) MB/s | 467 MB/s | 93.2 -> **30.9 us** (3.0x) | 487.5 -> **31.6 ms** (**15x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,547 MB/s**, SSE2 `find_byte` **38,523 MB/s**, statcache **93.2 -> 30.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **487.5 ms** to **31.6 ms** (**15.4x faster**, saving **911.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 416 ms | 132 ms | 377 ms | `ccache`: 153 ms | **273 ms** (1.38x) | **2.5 ms** (151x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 170 ms | 62 ms | 163 ms | `sccache`: n/a | **97 ms** (1.7x) | **3.5 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3659 ms | 3503 ms | 3659 ms | Gradle `--build-cache`: 3363 ms | — | **2.8 ms** (1316x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 358 ms | 133 ms | 360 ms | `ccache`: 157 ms | **268 ms** (1.34x) | **3.8 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 211 ms | 103 ms | 220 ms | `sccache`: n/a | **108 ms** (2.0x) | **4.6 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4476 ms | 4515 ms | 4476 ms | Gradle `--build-cache`: 4201 ms | — | **3.8 ms** (1169x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 448 ms | 148 ms | 447 ms | `ccache`: 162 ms | **161 ms** (2.8x) | **1.2 ms** (373x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 71 ms | 175 ms | `sccache`: 162 ms | **84 ms** (2.1x) | **2.1 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4340 ms | 4345 ms | 4340 ms | Gradle `--build-cache`: 4067 ms | — | **1.4 ms** (3014x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 710 ms | 133 ms | 360 ms | `ccache`: 126 ms | **133 ms** (2.7x) | **1.1 ms** (331x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 218 ms | 97 ms | 218 ms | `sccache`: 198 ms | **83 ms** (2.6x) | **1.8 ms** (121x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4750 ms | 4662 ms | 4750 ms | Gradle `--build-cache`: 4291 ms | — | **1.2 ms** (4026x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 743 ms | 201 ms | 882 ms | `ccache`: 349 ms | **382 ms** (2.3x) | **2.5 ms** (360x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 566 ms | 210 ms | 545 ms | `sccache`: 564 ms | **408 ms** (1.33x) | **5.1 ms** (107x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6973 ms | 5967 ms | 6973 ms | Gradle `--build-cache`: 4824 ms | — | **4.1 ms** (1709x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2042 ms | 298 ms | 2094 ms | `ccache`: 391 ms | **2129 ms** (0.98x) | **7.4 ms** (281x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 512 ms | 238 ms | 514 ms | `sccache`: n/a | **319 ms** (1.6x) | **6.6 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7523 ms | 7662 ms | 7523 ms | Gradle `--build-cache`: 7005 ms | — | **11.2 ms** (674x) |

Total archived runs in [`history.json`](history.json): **85**.
