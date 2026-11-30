# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9bcd676`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,508** (23x) | **16,412** (15x) | **1,050** (1.7x) MB/s | 404 MB/s | 133.3 -> **1.8 us** (75x) | 113.0 -> **8.6 ms** (**13x**) | 1x | 24.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,407** (24x) | **7,757** (8.0x) | **739** (1.21x) MB/s | 295 MB/s | 158.7 -> **1.4 us** (115x) | 139.2 -> **11.8 ms** (**12x**) | 1x | 52.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,695** (21x) | **64,201** (17x) | **1,483** (2.0x) MB/s | 2,950 MB/s | 28.2 -> **0.4 us** (67x) | 18.5 -> **1.3 ms** (**14x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,213** (46x) | **12,505** (4.3x) | **876** (1.23x) MB/s | 2,219 MB/s | 45.0 -> **0.7 us** (67x) | 105.3 -> **5.0 ms** (**21x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,308** (30x) | **16,000** (6.8x) | **913** (1.22x) MB/s | 903 MB/s | 51.8 -> **1.1 us** (48x) | 25.4 -> **4.4 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,999** (21x) | **46,638** (13x) | **1,454** (2.0x) MB/s | 593 MB/s | 55.8 -> **3.7 us** (15x) | 465.0 -> **26.6 ms** (**17x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (GCC): 12-job warm DAG shifted 2.0ms -> 5.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,999 MB/s**, SSE2 `find_byte` **46,638 MB/s**, statcache **55.8 -> 3.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **465.0 ms** to **26.6 ms** (**17.5x faster**, saving **876.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 527 ms | 142 ms | 510 ms | `ccache`: 139 ms | **156 ms** (3.3x) | **2.4 ms** (212x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 178 ms | 64 ms | 177 ms | `sccache`: n/a | **70 ms** (2.5x) | **4.3 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5532 ms | 5251 ms | 5532 ms | Gradle `--build-cache`: 4503 ms | — | **2.6 ms** (2103x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 373 ms | 153 ms | 376 ms | `ccache`: 198 ms | **150 ms** (2.5x) | **3.5 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 215 ms | 97 ms | 210 ms | `sccache`: n/a | **71 ms** (3.0x) | **4.2 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4560 ms | 4417 ms | 4560 ms | Gradle `--build-cache`: 4169 ms | — | **3.7 ms** (1229x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 92 ms | 339 ms | `ccache`: 92 ms | **83 ms** (4.1x) | **0.6 ms** (547x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 134 ms | 45 ms | 122 ms | `sccache`: 104 ms | **47 ms** (2.6x) | **1.5 ms** (80x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3877 ms | 3579 ms | 3877 ms | Gradle `--build-cache`: 3525 ms | — | **0.7 ms** (5385x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 1453 ms | 618 ms | 1343 ms | `ccache`: 747 ms | **910 ms** (1.48x) | **2.2 ms** (605x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 1203 ms | 501 ms | 967 ms | `sccache`: 1553 ms | **306 ms** (3.2x) | **3.6 ms** (271x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 9710 ms | 9457 ms | 9710 ms | Gradle `--build-cache`: 7650 ms | — | **3.4 ms** (2890x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 616 ms | 142 ms | 589 ms | `ccache`: 495 ms | **209 ms** (2.8x) | **1.2 ms** (483x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 422 ms | 166 ms | 405 ms | `sccache`: 540 ms | **184 ms** (2.2x) | **2.7 ms** (148x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3918 ms | 3711 ms | 3918 ms | Gradle `--build-cache`: 3169 ms | — | **2.6 ms** (1501x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1983 ms | 363 ms | 2353 ms | `ccache`: 398 ms | **1737 ms** (1.35x) | **5.5 ms** (426x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 420 ms | 189 ms | 421 ms | `sccache`: n/a | **155 ms** (2.7x) | **6.1 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6268 ms | 6070 ms | 6268 ms | Gradle `--build-cache`: 5683 ms | — | **9.7 ms** (649x) |

Total archived runs in [`history.json`](history.json): **21**.
