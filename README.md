# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`45bd7c6`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,019** (21x) | **15,870** (18x) | **1,028** (1.8x) MB/s | 350 MB/s | 149.4 -> **2.8 us** (53x) | 115.5 -> **10.1 ms** (**11x**) | 1x | 26.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,338** (24x) | **7,503** (7.6x) | **735** (1.23x) MB/s | 296 MB/s | 152.9 -> **1.6 us** (94x) | 140.3 -> **11.4 ms** (**12x**) | 1x | 55.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,392** (21x) | **64,239** (17x) | **1,469** (2.0x) MB/s | 2,735 MB/s | 28.9 -> **0.4 us** (70x) | 16.6 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,660** (47x) | **12,530** (4.3x) | **879** (1.25x) MB/s | 2,281 MB/s | 44.3 -> **0.7 us** (65x) | 19.9 -> **1.8 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,407** (26x) | **15,019** (5.5x) | **1,080** (1.48x) MB/s | 1,813 MB/s | 44.9 -> **0.9 us** (48x) | 26.4 -> **4.6 ms** (**5.7x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,979** (21x) | **29,369** (12x) | **1,212** (2.0x) MB/s | 479 MB/s | 100.0 -> **22.5 us** (4.4x) | 420.7 -> **35.6 ms** (**12x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,979 MB/s**, SSE2 `find_byte` **29,369 MB/s**, statcache **100.0 -> 22.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **420.7 ms** to **35.6 ms** (**11.8x faster**, saving **770.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 559 ms | 177 ms | 553 ms | `ccache`: 186 ms | **392 ms** (1.41x) | **3.4 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 243 ms | 81 ms | 213 ms | `sccache`: n/a | **82 ms** (2.6x) | **5.2 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5421 ms | 4933 ms | 5421 ms | Gradle `--build-cache`: 4899 ms | — | **3.8 ms** (1446x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 376 ms | 147 ms | 353 ms | `ccache`: 129 ms | **286 ms** (1.24x) | **4.3 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 216 ms | 100 ms | 221 ms | `sccache`: n/a | **75 ms** (2.9x) | **4.7 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4764 ms | 4704 ms | 4764 ms | Gradle `--build-cache`: 4228 ms | — | **4.1 ms** (1170x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 350 ms | 104 ms | 348 ms | `ccache`: 101 ms | **108 ms** (3.2x) | **0.7 ms** (536x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 49 ms | 133 ms | `sccache`: 112 ms | **48 ms** (2.8x) | **1.6 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3700 ms | 3883 ms | 3700 ms | Gradle `--build-cache`: 3318 ms | — | **0.7 ms** (5000x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 472 ms | 162 ms | 681 ms | `ccache`: 133 ms | **140 ms** (4.9x) | **0.9 ms** (717x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 103 ms | 239 ms | `sccache`: 201 ms | **54 ms** (4.5x) | **1.6 ms** (145x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5005 ms | 5212 ms | 5005 ms | Gradle `--build-cache`: 4640 ms | — | **1.1 ms** (4722x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 602 ms | 167 ms | 602 ms | `ccache`: 253 ms | **245 ms** (2.5x) | **1.3 ms** (478x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 359 ms | 138 ms | 385 ms | `sccache`: 361 ms | **207 ms** (1.9x) | **2.5 ms** (155x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3627 ms | 3752 ms | 3627 ms | Gradle `--build-cache`: 3389 ms | — | **2.3 ms** (1570x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2286 ms | 296 ms | 2264 ms | `ccache`: 424 ms | **2365 ms** (0.96x) | **9.9 ms** (228x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 503 ms | 235 ms | 504 ms | `sccache`: n/a | **201 ms** (2.5x) | **9.0 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8286 ms | 7812 ms | 8286 ms | Gradle `--build-cache`: 7469 ms | — | **15.1 ms** (550x) |

Total archived runs in [`history.json`](history.json): **54**.
