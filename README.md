# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`79be32f`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **6,958** (21x) | **15,854** (18x) | **1,039** (1.9x) MB/s | 355 MB/s | 158.3 -> **24.0 us** (6.6x) | 104.0 -> **9.4 ms** (**11x**) | 1x | 22.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,505** (25x) | **7,924** (7.8x) | **738** (1.18x) MB/s | 310 MB/s | 170.8 -> **15.7 us** (11x) | 154.6 -> **11.6 ms** (**13x**) | 1x | 49.8 MiB |
| **Linux x64 (GCC)** | ASM | **8,954** (21x) | **44,605** (13x) | **1,528** (2.1x) MB/s | 2,337 MB/s | 42.5 -> **10.5 us** (4.0x) | 19.1 -> **2.3 ms** (**8.4x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,654** (47x) | **12,589** (4.0x) | **878** (1.24x) MB/s | 2,430 MB/s | 49.4 -> **6.1 us** (8.0x) | 18.7 -> **1.9 ms** (**9.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,973** (24x) | **14,724** (7.1x) | **1,053** (1.5x) MB/s | 616 MB/s | 62.7 -> **20.8 us** (3.0x) | 94.1 -> **6.3 ms** (**15x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,071** (21x) | **29,903** (10x) | **1,224** (2.1x) MB/s | 480 MB/s | 128.2 -> **53.6 us** (2.4x) | 376.5 -> **38.8 ms** (**9.7x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.8x -> 20.6x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.2ms -> 9.4ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 6.3ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 24.1ms -> 38.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,071 MB/s**, SSE2 `find_byte` **29,903 MB/s**, statcache **128.2 -> 53.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **376.5 ms** to **38.8 ms** (**9.7x faster**, saving **675.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 552 ms | 176 ms | 547 ms | `ccache`: 178 ms | **389 ms** (1.41x) | **3.6 ms** (154x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 211 ms | 80 ms | 214 ms | `sccache`: n/a | **122 ms** (1.8x) | **4.9 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5300 ms | 5261 ms | 5300 ms | Gradle `--build-cache`: 4964 ms | — | **3.6 ms** (1464x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 379 ms | 140 ms | 364 ms | `ccache`: 138 ms | **288 ms** (1.27x) | **4.5 ms** (81x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 106 ms | 229 ms | `sccache`: n/a | **122 ms** (1.9x) | **5.1 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4790 ms | 4864 ms | 4790 ms | Gradle `--build-cache`: 4432 ms | — | **4.1 ms** (1163x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 442 ms | 154 ms | 440 ms | `ccache`: 159 ms | **163 ms** (2.7x) | **1.3 ms** (328x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 173 ms | 66 ms | 172 ms | `sccache`: 164 ms | **83 ms** (2.1x) | **2.1 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4278 ms | 5133 ms | 4278 ms | Gradle `--build-cache`: 4467 ms | — | **1.5 ms** (2890x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 136 ms | 354 ms | `ccache`: 131 ms | **134 ms** (2.6x) | **1.1 ms** (319x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 227 ms | 101 ms | 223 ms | `sccache`: 194 ms | **91 ms** (2.4x) | **1.8 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4687 ms | 4662 ms | 4687 ms | Gradle `--build-cache`: 4311 ms | — | **1.2 ms** (3750x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 909 ms | 241 ms | 1065 ms | `ccache`: 306 ms | **387 ms** (2.8x) | **2.6 ms** (405x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 435 ms | 183 ms | 474 ms | `sccache`: 430 ms | **337 ms** (1.41x) | **3.0 ms** (157x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5312 ms | 5222 ms | 5312 ms | Gradle `--build-cache`: 3912 ms | — | **3.8 ms** (1402x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2259 ms | 304 ms | 2329 ms | `ccache`: 1461 ms | **2733 ms** (0.85x) | **11.5 ms** (203x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 516 ms | 234 ms | 511 ms | `sccache`: n/a | **337 ms** (1.5x) | **9.2 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8528 ms | 8079 ms | 8528 ms | Gradle `--build-cache`: 7616 ms | — | **17.7 ms** (482x) |

Total archived runs in [`history.json`](history.json): **68**.
