# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`66766a8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,755** (20x) | **18,470** (16x) | 593 MB/s | 444 MB/s | 206.0 -> **1.9 us** (109x) | 97.6 -> **7.0 ms** (**14x**) | 1x | 20.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,340** (24x) | **7,962** (8.1x) | 363 MB/s | 297 MB/s | 268.8 -> **1.4 us** (198x) | 145.3 -> **11.2 ms** (**13x**) | 1x | 53.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,818** (20x) | **31,371** (12x) | 486 MB/s | 1,804 MB/s | 89.3 -> **1.4 us** (65x) | 24.3 -> **2.5 ms** (**9.6x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,816** (48x) | **12,667** (4.1x) | 364 MB/s | 2,361 MB/s | 100.7 -> **0.7 us** (151x) | 38.7 -> **1.8 ms** (**21x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,170** (24x) | **13,605** (10x) | 272 MB/s | 742 MB/s | 135.9 -> **1.1 us** (123x) | 64.8 -> **6.1 ms** (**11x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,298** (21x) | **56,604** (18x) | 407 MB/s | 670 MB/s | 116.7 -> **3.0 us** (39x) | 365.4 -> **30.8 ms** (**12x**) | 2x | 4.9 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,298 MB/s**, SSE2 `find_byte` **56,604 MB/s**, statcache **116.7 -> 3.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **365.4 ms** to **30.8 ms** (**11.9x faster**, saving **669.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 450 ms | 241 ms | 485 ms | `ccache`: 146 ms | **160 ms** (3.0x) | **2.4 ms** (199x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 173 ms | 66 ms | 206 ms | `sccache`: n/a | **72 ms** (2.9x) | **4.4 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4115 ms | 4319 ms | 4115 ms | Gradle `--build-cache`: 4027 ms | — | **2.9 ms** (1439x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 399 ms | 145 ms | 382 ms | `ccache`: 138 ms | **163 ms** (2.3x) | **3.7 ms** (102x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 107 ms | 238 ms | `sccache`: n/a | **82 ms** (2.9x) | **5.1 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5003 ms | 4964 ms | 5003 ms | Gradle `--build-cache`: 4586 ms | — | **4.1 ms** (1208x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 569 ms | 168 ms | 569 ms | `ccache`: 184 ms | **151 ms** (3.8x) | **1.1 ms** (513x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 199 ms | 75 ms | 204 ms | `sccache`: 189 ms | **65 ms** (3.1x) | **2.9 ms** (72x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5657 ms | 5715 ms | 5657 ms | Gradle `--build-cache`: 5225 ms | — | **1.5 ms** (3771x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 359 ms | 140 ms | 364 ms | `ccache`: 130 ms | **123 ms** (3.0x) | **0.9 ms** (404x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 225 ms | 100 ms | 221 ms | `sccache`: 202 ms | **54 ms** (4.1x) | **2.3 ms** (96x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4826 ms | 4812 ms | 4826 ms | Gradle `--build-cache`: 4546 ms | — | **1.1 ms** (4348x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 869 ms | 209 ms | 834 ms | `ccache`: 440 ms | **256 ms** (3.3x) | **2.1 ms** (390x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 516 ms | 207 ms | 481 ms | `sccache`: 755 ms | **215 ms** (2.2x) | **9.1 ms** (53x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5430 ms | 5604 ms | 5430 ms | Gradle `--build-cache`: 5699 ms | — | **3.2 ms** (1686x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1483 ms | 234 ms | 1492 ms | `ccache`: 322 ms | **293 ms** (5.1x) | **5.5 ms** (269x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 430 ms | 196 ms | 485 ms | `sccache`: n/a | **183 ms** (2.6x) | **5.8 ms** (84x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5819 ms | 5778 ms | 5819 ms | Gradle `--build-cache`: 5279 ms | — | **9.0 ms** (644x) |

Total archived runs in [`history.json`](history.json): **6**.
