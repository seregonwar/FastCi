# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ca90650`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,486** (26x) | **23,182** (19x) | **1,316** (1.9x) MB/s | 464 MB/s | 86.3 -> **1.0 us** (90x) | 77.7 -> **6.3 ms** (**12x**) | 1x | 21.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,187** (24x) | **7,731** (7.9x) | **735** (1.23x) MB/s | 303 MB/s | 157.4 -> **1.5 us** (103x) | 172.7 -> **12.7 ms** (**14x**) | 1x | 43.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,473** (21x) | **64,213** (17x) | **1,472** (2.0x) MB/s | 2,690 MB/s | 28.9 -> **0.4 us** (71x) | 16.9 -> **1.3 ms** (**13x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,611** (47x) | **12,646** (4.3x) | **875** (1.23x) MB/s | 2,485 MB/s | 44.0 -> **0.7 us** (65x) | 23.6 -> **2.1 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,948** (27x) | **14,052** (7.0x) | **879** (1.26x) MB/s | 627 MB/s | 48.9 -> **1.1 us** (46x) | 31.8 -> **6.2 ms** (**5.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,606** (19x) | **40,080** (14x) | **1,124** (1.9x) MB/s | 472 MB/s | 65.7 -> **3.6 us** (18x) | 342.7 -> **36.9 ms** (**9.3x**) | 2x | 5.6 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,606 MB/s**, SSE2 `find_byte` **40,080 MB/s**, statcache **65.7 -> 3.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **342.7 ms** to **36.9 ms** (**9.3x faster**, saving **611.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 555 ms | 112 ms | 364 ms | `ccache`: 109 ms | **219 ms** (1.7x) | **2.2 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 157 ms | 55 ms | 153 ms | `sccache`: n/a | **65 ms** (2.3x) | **3.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4179 ms | 4232 ms | 4179 ms | Gradle `--build-cache`: 3746 ms | — | **2.2 ms** (1866x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 559 ms | 148 ms | 392 ms | `ccache`: 139 ms | **259 ms** (1.5x) | **3.6 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 246 ms | 109 ms | 247 ms | `sccache`: n/a | **83 ms** (3.0x) | **5.0 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4675 ms | 4639 ms | 4675 ms | Gradle `--build-cache`: 4518 ms | — | **4.1 ms** (1140x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 103 ms | 355 ms | `ccache`: 108 ms | **109 ms** (3.2x) | **0.7 ms** (546x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 146 ms | 51 ms | 142 ms | `sccache`: 122 ms | **49 ms** (2.9x) | **1.6 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4002 ms | 3920 ms | 4002 ms | Gradle `--build-cache`: 3668 ms | — | **0.8 ms** (5197x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 386 ms | 144 ms | 385 ms | `ccache`: 140 ms | **143 ms** (2.7x) | **0.9 ms** (410x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 237 ms | 105 ms | 235 ms | `sccache`: 214 ms | **55 ms** (4.2x) | **1.8 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5095 ms | 5048 ms | 5095 ms | Gradle `--build-cache`: 4736 ms | — | **1.1 ms** (4632x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 541 ms | 139 ms | 586 ms | `ccache`: 246 ms | **288 ms** (2.0x) | **1.6 ms** (362x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 456 ms | 188 ms | 467 ms | `sccache`: 720 ms | **218 ms** (2.1x) | **3.2 ms** (145x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8189 ms | 7198 ms | 8189 ms | Gradle `--build-cache`: 5710 ms | — | **2.5 ms** (3224x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2017 ms | 311 ms | 2021 ms | `ccache`: 381 ms | **2129 ms** (0.95x) | **5.8 ms** (346x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 507 ms | 232 ms | 519 ms | `sccache`: n/a | **206 ms** (2.5x) | **6.8 ms** (77x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7815 ms | 7731 ms | 7815 ms | Gradle `--build-cache`: 7158 ms | — | **9.8 ms** (797x) |

Total archived runs in [`history.json`](history.json): **40**.
