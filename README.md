# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`bc111a4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,976** (21x) | **16,157** (16x) | **1,049** (1.8x) MB/s | 338 MB/s | 154.7 -> **2.4 us** (65x) | 110.3 -> **9.4 ms** (**12x**) | 1x | 23.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,461** (24x) | **7,939** (8.1x) | **739** (1.20x) MB/s | 307 MB/s | 175.4 -> **1.6 us** (110x) | 162.3 -> **11.4 ms** (**14x**) | 1x | 53.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,466** (21x) | **64,199** (17x) | **1,480** (2.0x) MB/s | 2,602 MB/s | 29.1 -> **0.4 us** (71x) | 16.2 -> **1.2 ms** (**14x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,291** (47x) | **12,411** (4.1x) | **871** (1.23x) MB/s | 2,244 MB/s | 45.0 -> **0.7 us** (66x) | 36.2 -> **2.1 ms** (**17x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,264** (24x) | **15,605** (5.7x) | **1,120** (1.5x) MB/s | 1,089 MB/s | 54.1 -> **1.0 us** (53x) | 111.9 -> **6.1 ms** (**18x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,255** (21x) | **66,007** (16x) | **1,467** (3.1x) MB/s | 819 MB/s | 47.2 -> **3.1 us** (15x) | 416.0 -> **17.6 ms** (**24x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.6ms -> 9.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,255 MB/s**, SSE2 `find_byte` **66,007 MB/s**, statcache **47.2 -> 3.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **416.0 ms** to **17.6 ms** (**23.7x faster**, saving **796.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 792 ms | 165 ms | 553 ms | `ccache`: 166 ms | **190 ms** (2.9x) | **2.7 ms** (204x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 233 ms | 78 ms | 206 ms | `sccache`: n/a | **78 ms** (2.6x) | **4.5 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5770 ms | 5402 ms | 5770 ms | Gradle `--build-cache`: 5278 ms | — | **3.2 ms** (1792x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 394 ms | 143 ms | 392 ms | `ccache`: 141 ms | **166 ms** (2.4x) | **3.6 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 107 ms | 243 ms | `sccache`: n/a | **78 ms** (3.1x) | **5.3 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5254 ms | 5187 ms | 5254 ms | Gradle `--build-cache`: 4814 ms | — | **4.8 ms** (1083x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 103 ms | 349 ms | `ccache`: 104 ms | **96 ms** (3.6x) | **0.6 ms** (563x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 52 ms | 148 ms | `sccache`: 127 ms | **49 ms** (3.0x) | **1.5 ms** (99x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3762 ms | 3779 ms | 3762 ms | Gradle `--build-cache`: 3686 ms | — | **0.8 ms** (5016x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 385 ms | 147 ms | 401 ms | `ccache`: 143 ms | **141 ms** (2.9x) | **0.9 ms** (422x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 243 ms | 111 ms | 243 ms | `sccache`: 216 ms | **56 ms** (4.3x) | **1.8 ms** (138x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5369 ms | 5147 ms | 5369 ms | Gradle `--build-cache`: 4792 ms | — | **1.1 ms** (5065x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 712 ms | 188 ms | 690 ms | `ccache`: 295 ms | **176 ms** (3.9x) | **1.3 ms** (527x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 415 ms | 160 ms | 378 ms | `sccache`: 484 ms | **172 ms** (2.2x) | **3.4 ms** (112x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4368 ms | 3692 ms | 4368 ms | Gradle `--build-cache`: 4751 ms | — | **4.2 ms** (1050x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1230 ms | 198 ms | 1326 ms | `ccache`: 254 ms | **254 ms** (5.2x) | **3.7 ms** (356x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 339 ms | 165 ms | 343 ms | `sccache`: n/a | **127 ms** (2.7x) | **4.0 ms** (85x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4758 ms | 4546 ms | 4758 ms | Gradle `--build-cache`: 4226 ms | — | **6.7 ms** (707x) |

Total archived runs in [`history.json`](history.json): **12**.
