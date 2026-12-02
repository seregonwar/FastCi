# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5b685e1`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,916** (21x) | **20,413** (18x) | **1,315** (1.8x) MB/s | 440 MB/s | 126.1 -> **20.0 us** (6.3x) | 106.6 -> **8.1 ms** (**13x**) | 1x | 25.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,251** (24x) | **7,828** (8.1x) | **740** (1.20x) MB/s | 345 MB/s | 165.8 -> **13.9 us** (12x) | 148.8 -> **13.7 ms** (**11x**) | 1x | 59.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,863** (21x) | **38,934** (14x) | **1,221** (2.0x) MB/s | 1,778 MB/s | 48.2 -> **10.8 us** (4.5x) | 21.9 -> **2.8 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,106** (48x) | **12,587** (4.0x) | **878** (1.24x) MB/s | 2,280 MB/s | 50.8 -> **6.4 us** (8.0x) | 23.9 -> **2.1 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,912** (21x) | **15,584** (6.6x) | **945** (1.5x) MB/s | 586 MB/s | 76.9 -> **14.6 us** (5.3x) | 64.7 -> **6.9 ms** (**9.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,760** (18x) | **38,873** (15x) | **1,125** (1.9x) MB/s | 480 MB/s | 91.7 -> **31.0 us** (3.0x) | 394.4 -> **31.2 ms** (**13x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,760 MB/s**, SSE2 `find_byte` **38,873 MB/s**, statcache **91.7 -> 31.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **394.4 ms** to **31.2 ms** (**12.6x faster**, saving **726.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 461 ms | 151 ms | 790 ms | `ccache`: 153 ms · `sccache`: 167 ms | **358 ms** (2.2x) | **2.9 ms** (270x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 178 ms | 69 ms | 186 ms | `sccache`: 175 ms | **111 ms** (1.7x) | **4.2 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4684 ms | 4216 ms | 4684 ms | Gradle `--build-cache`: 4086 ms | — | **2.9 ms** (1604x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 374 ms | 138 ms | 418 ms | `ccache`: 135 ms · `sccache`: 152 ms | **289 ms** (1.44x) | **3.9 ms** (107x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 227 ms | 101 ms | 226 ms | `sccache`: 209 ms | **110 ms** (2.1x) | **5.0 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4820 ms | 4761 ms | 4820 ms | Gradle `--build-cache`: 4367 ms | — | **4.1 ms** (1181x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 559 ms | 164 ms | 553 ms | `ccache`: 168 ms · `sccache`: 188 ms | **189 ms** (2.9x) | **1.5 ms** (371x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 201 ms | 76 ms | 199 ms | `sccache`: 185 ms | **89 ms** (2.2x) | **2.5 ms** (79x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5643 ms | 5605 ms | 5643 ms | Gradle `--build-cache`: 5115 ms | — | **1.8 ms** (3188x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 659 ms | 142 ms | 397 ms | `ccache`: 140 ms · `sccache`: 161 ms | **147 ms** (2.7x) | **1.1 ms** (351x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 247 ms | 109 ms | 248 ms | `sccache`: 219 ms | **109 ms** (2.3x) | **1.9 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5280 ms | 5115 ms | 5280 ms | Gradle `--build-cache`: 4846 ms | — | **1.2 ms** (4258x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 777 ms | 239 ms | 1054 ms | `ccache`: 476 ms · `sccache`: 347 ms | **438 ms** (2.4x) | **7.5 ms** (141x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 916 ms | 228 ms | 493 ms | `sccache`: 514 ms | **315 ms** (1.6x) | **10.5 ms** (47x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6366 ms | 6173 ms | 6366 ms | Gradle `--build-cache`: 5678 ms | — | **7.7 ms** (823x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1940 ms | 276 ms | 1934 ms | `ccache`: 374 ms · `sccache`: 1306 ms | **2054 ms** (0.94x) | **7.5 ms** (257x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 495 ms | 229 ms | 496 ms | `sccache`: 689 ms | **303 ms** (1.6x) | **6.7 ms** (74x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7590 ms | 7254 ms | 7590 ms | Gradle `--build-cache`: 7022 ms | — | **10.5 ms** (726x) |

Total archived runs in [`history.json`](history.json): **93**.
