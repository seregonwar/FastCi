# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e10cc27`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,951** (21x) | **16,131** (16x) | **1,046** (1.8x) MB/s | 334 MB/s | 100.5 -> **16.4 us** (6.1x) | 92.5 -> **8.7 ms** (**11x**) | 1x | 18.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,325** (24x) | **7,888** (7.9x) | **739** (1.20x) MB/s | 322 MB/s | 92.4 -> **14.1 us** (6.5x) | 133.6 -> **11.3 ms** (**12x**) | 1x | 48.4 MiB |
| **Linux x64 (GCC)** | ASM | **7,805** (22x) | **43,341** (15x) | **1,201** (2.1x) MB/s | 2,136 MB/s | 40.5 -> **6.3 us** (6.4x) | 18.0 -> **1.8 ms** (**9.9x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,508** (47x) | **12,585** (4.1x) | **877** (1.25x) MB/s | 2,410 MB/s | 51.1 -> **8.2 us** (6.2x) | 14.4 -> **1.9 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,255** (22x) | **16,327** (5.9x) | **1,179** (1.6x) MB/s | 726 MB/s | 55.9 -> **12.2 us** (4.6x) | 52.0 -> **8.7 ms** (**6.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,416** (21x) | **63,425** (16x) | **1,413** (3.1x) MB/s | 735 MB/s | 67.4 -> **17.7 us** (3.8x) | 443.4 -> **20.9 ms** (**21x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.2ms -> 8.7ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.1ms -> 8.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,416 MB/s**, SSE2 `find_byte` **63,425 MB/s**, statcache **67.4 -> 17.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **443.4 ms** to **20.9 ms** (**21.2x faster**, saving **845.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 562 ms | 159 ms | 546 ms | `ccache`: 161 ms · `sccache`: 182 ms | **199 ms** (2.7x) | **3.1 ms** (178x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 199 ms | 76 ms | 196 ms | `sccache`: 184 ms | **78 ms** (2.5x) | **4.2 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5403 ms | 5464 ms | 5403 ms | Gradle `--build-cache`: 5182 ms | — | **3.6 ms** (1518x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 512 ms | 132 ms | 349 ms | `ccache`: 125 ms · `sccache`: 141 ms | **158 ms** (2.2x) | **4.3 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 221 ms | 101 ms | 223 ms | `sccache`: 188 ms | **68 ms** (3.3x) | **4.3 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4559 ms | 4517 ms | 4559 ms | Gradle `--build-cache`: 4223 ms | — | **3.9 ms** (1184x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 479 ms | 129 ms | 871 ms | `ccache`: 128 ms · `sccache`: 147 ms | **123 ms** (7.1x) | **1.0 ms** (837x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 184 ms | 63 ms | 178 ms | `sccache`: 161 ms | **47 ms** (3.8x) | **2.1 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5314 ms | 5089 ms | 5314 ms | Gradle `--build-cache`: 4350 ms | — | **1.1 ms** (4787x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 351 ms | 128 ms | 349 ms | `ccache`: 128 ms · `sccache`: 142 ms | **120 ms** (2.9x) | **1.2 ms** (299x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 219 ms | 101 ms | 217 ms | `sccache`: 189 ms | **44 ms** (4.9x) | **1.7 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4625 ms | 4584 ms | 4625 ms | Gradle `--build-cache`: 4249 ms | — | **1.2 ms** (3886x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 858 ms | 196 ms | 978 ms | `ccache`: 385 ms · `sccache`: 363 ms | **381 ms** (2.6x) | **3.0 ms** (321x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 714 ms | 272 ms | 588 ms | `sccache`: 640 ms | **263 ms** (2.2x) | **4.2 ms** (139x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6720 ms | 7023 ms | 6720 ms | Gradle `--build-cache`: 5326 ms | — | **5.0 ms** (1352x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1308 ms | 196 ms | 1302 ms | `ccache`: 272 ms · `sccache`: 782 ms | **210 ms** (6.2x) | **4.9 ms** (267x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 401 ms | 171 ms | 371 ms | `sccache`: 515 ms | **173 ms** (2.1x) | **4.6 ms** (80x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5322 ms | 5090 ms | 5322 ms | Gradle `--build-cache`: 4839 ms | — | **7.6 ms** (701x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **183**.
