# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2092feb`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,082** (21x) | **29,028** (15x) | **1,276** (2.9x) MB/s | 610 MB/s | 122.0 -> **16.9 us** (7.2x) | 86.4 -> **7.3 ms** (**12x**) | 1x | 23.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,433** (25x) | **8,123** (8.1x) | **737** (1.23x) MB/s | 284 MB/s | 178.2 -> **15.5 us** (12x) | 148.0 -> **12.3 ms** (**12x**) | 1x | 51.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,627** (21x) | **61,654** (17x) | **1,481** (2.0x) MB/s | 2,784 MB/s | 32.2 -> **4.0 us** (7.9x) | 10.3 -> **1.4 ms** (**7.2x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,141** (48x) | **12,711** (4.1x) | **876** (1.24x) MB/s | 2,508 MB/s | 49.9 -> **6.2 us** (8.1x) | 15.5 -> **1.9 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,151** (19x) | **19,293** (6.5x) | **1,303** (1.6x) MB/s | 1,746 MB/s | 53.7 -> **12.5 us** (4.3x) | 23.6 -> **5.0 ms** (**4.7x**) | 10x | 2.9 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,367** (18x) | **39,565** (21x) | **1,081** (2.0x) MB/s | 451 MB/s | 95.3 -> **32.7 us** (2.9x) | 421.9 -> **42.2 ms** (**10.0x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 28.6ms -> 42.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,367 MB/s**, SSE2 `find_byte` **39,565 MB/s**, statcache **95.3 -> 32.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **421.9 ms** to **42.2 ms** (**10.0x faster**, saving **759.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 433 ms | 137 ms | 430 ms | `ccache`: 146 ms · `sccache`: 151 ms | **275 ms** (1.6x) | **2.5 ms** (171x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 177 ms | 66 ms | 192 ms | `sccache`: 185 ms | **130 ms** (1.48x) | **3.4 ms** (57x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3982 ms | 3831 ms | 3982 ms | Gradle `--build-cache`: 3670 ms | — | **2.6 ms** (1555x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 546 ms | 142 ms | 381 ms | `ccache`: 137 ms · `sccache`: 153 ms | **293 ms** (1.30x) | **4.1 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 248 ms | 110 ms | 243 ms | `sccache`: 218 ms | **168 ms** (1.44x) | **5.0 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5209 ms | 4935 ms | 5209 ms | Gradle `--build-cache`: 4728 ms | — | **4.8 ms** (1090x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 95 ms | 341 ms | `ccache`: 96 ms · `sccache`: 109 ms | **106 ms** (3.2x) | **0.8 ms** (454x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 138 ms | 47 ms | 132 ms | `sccache`: 110 ms | **69 ms** (1.9x) | **1.6 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4049 ms | 3823 ms | 4049 ms | Gradle `--build-cache`: 3738 ms | — | **0.8 ms** (4937x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 138 ms | 372 ms | `ccache`: 132 ms · `sccache`: 151 ms | **138 ms** (2.7x) | **1.1 ms** (332x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 103 ms | 233 ms | `sccache`: 209 ms | **135 ms** (1.7x) | **1.9 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5024 ms | 5006 ms | 5024 ms | Gradle `--build-cache`: 4560 ms | — | **1.2 ms** (4152x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 367 ms | 141 ms | 358 ms | `ccache`: 171 ms · `sccache`: 168 ms | **194 ms** (1.8x) | **2.0 ms** (179x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 323 ms | 110 ms | 279 ms | `sccache`: 268 ms | **219 ms** (1.27x) | **2.2 ms** (126x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2910 ms | 3085 ms | 2910 ms | Gradle `--build-cache`: 3209 ms | — | **2.8 ms** (1050x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2053 ms | 272 ms | 2086 ms | `ccache`: 390 ms · `sccache`: 1383 ms | **438 ms** (4.8x) | **8.5 ms** (245x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 523 ms | 236 ms | 553 ms | `sccache`: 753 ms | **379 ms** (1.46x) | **7.3 ms** (76x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7868 ms | 7641 ms | 7868 ms | Gradle `--build-cache`: 7200 ms | — | **11.7 ms** (671x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **114**.
