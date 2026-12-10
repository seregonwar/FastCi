# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9b67fc4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,939** (21x) | **16,166** (16x) | **1,048** (1.8x) MB/s | 350 MB/s | 104.2 -> **16.8 us** (6.2x) | 91.6 -> **9.0 ms** (**10x**) | 1x | 20.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,218** (38x) | **12,167** (8.2x) | **937** (1.18x) MB/s | 438 MB/s | 74.9 -> **10.0 us** (7.5x) | 104.0 -> **8.5 ms** (**12x**) | 1x | 55.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,548** (21x) | **64,208** (18x) | **1,467** (2.0x) MB/s | 2,862 MB/s | 33.0 -> **4.7 us** (7.0x) | 10.5 -> **1.3 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,172** (46x) | **12,593** (4.1x) | **880** (1.24x) MB/s | 2,429 MB/s | 51.6 -> **8.1 us** (6.4x) | 16.9 -> **2.1 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,981** (21x) | **16,575** (5.9x) | **1,200** (1.7x) MB/s | 1,128 MB/s | 58.8 -> **14.2 us** (4.1x) | 33.5 -> **8.1 ms** (**4.1x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,925** (21x) | **37,570** (14x) | **1,218** (2.0x) MB/s | 457 MB/s | 112.9 -> **36.5 us** (3.1x) | 512.9 -> **42.5 ms** (**12x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 8.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,925 MB/s**, SSE2 `find_byte` **37,570 MB/s**, statcache **112.9 -> 36.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **512.9 ms** to **42.5 ms** (**12.1x faster**, saving **940.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 567 ms | 156 ms | 552 ms | `ccache`: 163 ms · `sccache`: 183 ms | **195 ms** (2.8x) | **3.1 ms** (176x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 197 ms | 74 ms | 196 ms | `sccache`: 181 ms | **75 ms** (2.6x) | **4.2 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5453 ms | 5665 ms | 5453 ms | Gradle `--build-cache`: 4897 ms | — | **3.9 ms** (1405x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 252 ms | 87 ms | 251 ms | `ccache`: 82 ms · `sccache`: 92 ms | **107 ms** (2.3x) | **2.7 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 158 ms | 72 ms | 157 ms | `sccache`: 142 ms | **52 ms** (3.0x) | **3.5 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2726 ms | 2663 ms | 2726 ms | Gradle `--build-cache`: 2367 ms | — | **2.5 ms** (1095x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 342 ms | 96 ms | 341 ms | `ccache`: 104 ms · `sccache`: 113 ms | **95 ms** (3.6x) | **0.8 ms** (427x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 149 ms | 52 ms | 142 ms | `sccache`: 122 ms | **40 ms** (3.6x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4154 ms | 3744 ms | 4154 ms | Gradle `--build-cache`: 3538 ms | — | **0.8 ms** (5128x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 140 ms | 380 ms | `ccache`: 134 ms · `sccache`: 155 ms | **125 ms** (3.0x) | **1.2 ms** (322x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 105 ms | 236 ms | `sccache`: 205 ms | **49 ms** (4.8x) | **1.7 ms** (136x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5023 ms | 4872 ms | 5023 ms | Gradle `--build-cache`: 4554 ms | — | **1.2 ms** (4186x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 841 ms | 211 ms | 863 ms | `ccache`: 355 ms · `sccache`: 279 ms | **319 ms** (2.7x) | **2.5 ms** (351x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 475 ms | 196 ms | 487 ms | `sccache`: 406 ms | **158 ms** (3.1x) | **2.5 ms** (196x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6612 ms | 6663 ms | 6612 ms | Gradle `--build-cache`: 4590 ms | — | **4.3 ms** (1552x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2400 ms | 301 ms | 2354 ms | `ccache`: 411 ms · `sccache`: 1122 ms | **399 ms** (5.9x) | **9.8 ms** (239x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 576 ms | 252 ms | 564 ms | `sccache`: 726 ms | **236 ms** (2.4x) | **9.6 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8538 ms | 8515 ms | 8538 ms | Gradle `--build-cache`: 7953 ms | — | **17.2 ms** (496x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **160**.
