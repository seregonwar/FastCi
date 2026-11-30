# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6445acc`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,980** (21x) | **20,101** (17x) | **1,318** (1.8x) MB/s | 439 MB/s | 111.7 -> **1.9 us** (60x) | 98.7 -> **6.9 ms** (**14x**) | 1x | 20.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,521** (25x) | **7,779** (7.8x) | **735** (1.23x) MB/s | 317 MB/s | 155.7 -> **1.4 us** (112x) | 147.9 -> **11.2 ms** (**13x**) | 1x | 57.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,975** (21x) | **42,512** (16x) | **1,270** (2.1x) MB/s | 1,848 MB/s | 39.5 -> **1.4 us** (29x) | 25.6 -> **2.5 ms** (**10x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,549** (47x) | **12,499** (4.0x) | **875** (1.23x) MB/s | 2,462 MB/s | 44.0 -> **0.7 us** (66x) | 29.9 -> **1.9 ms** (**16x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,711** (23x) | **16,667** (11x) | **668** (0.97x) MB/s | 808 MB/s | 71.6 -> **3.2 us** (22x) | 52.1 -> **6.3 ms** (**8.2x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,011** (21x) | **36,265** (15x) | **1,217** (2.1x) MB/s | 492 MB/s | 75.4 -> **4.8 us** (16x) | 525.0 -> **41.7 ms** (**13x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.6x
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.1ms -> 6.9ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.3ms -> 6.3ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 22.2ms -> 41.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,011 MB/s**, SSE2 `find_byte` **36,265 MB/s**, statcache **75.4 -> 4.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **525.0 ms** to **41.7 ms** (**12.6x faster**, saving **966.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 452 ms | 146 ms | 444 ms | `ccache`: 146 ms | **169 ms** (2.6x) | **2.5 ms** (180x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 182 ms | 68 ms | 182 ms | `sccache`: n/a | **72 ms** (2.5x) | **3.7 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4803 ms | 4235 ms | 4803 ms | Gradle `--build-cache`: 4301 ms | — | **2.8 ms** (1697x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 590 ms | 133 ms | 359 ms | `ccache`: 136 ms | **157 ms** (2.3x) | **3.2 ms** (113x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 226 ms | 101 ms | 221 ms | `sccache`: n/a | **73 ms** (3.0x) | **4.5 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4770 ms | 4716 ms | 4770 ms | Gradle `--build-cache`: 4336 ms | — | **3.7 ms** (1279x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 549 ms | 162 ms | 553 ms | `ccache`: 166 ms | **151 ms** (3.7x) | **1.1 ms** (507x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 197 ms | 74 ms | 197 ms | `sccache`: 181 ms | **58 ms** (3.4x) | **2.3 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5780 ms | 5415 ms | 5780 ms | Gradle `--build-cache`: 5046 ms | — | **1.5 ms** (3905x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 143 ms | 386 ms | `ccache`: 135 ms | **127 ms** (3.0x) | **0.9 ms** (429x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 102 ms | 226 ms | `sccache`: 200 ms | **55 ms** (4.1x) | **1.7 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5033 ms | 4899 ms | 5033 ms | Gradle `--build-cache`: 4484 ms | — | **1.1 ms** (4703x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 938 ms | 235 ms | 893 ms | `ccache`: 392 ms | **276 ms** (3.2x) | **1.8 ms** (496x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 739 ms | 273 ms | 557 ms | `sccache`: 740 ms | **223 ms** (2.5x) | **4.9 ms** (114x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6403 ms | 6442 ms | 6403 ms | Gradle `--build-cache`: 5532 ms | — | **4.4 ms** (1445x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2266 ms | 322 ms | 2289 ms | `ccache`: 416 ms | **384 ms** (6.0x) | **7.3 ms** (315x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 605 ms | 242 ms | 546 ms | `sccache`: n/a | **200 ms** (2.7x) | **8.2 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8270 ms | 7960 ms | 8270 ms | Gradle `--build-cache`: 7393 ms | — | **13.8 ms** (598x) |

Total archived runs in [`history.json`](history.json): **10**.
