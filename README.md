# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`270f3a7`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,952** (21x) | **19,943** (17x) | **1,326** (1.8x) MB/s | 447 MB/s | 89.9 -> **16.8 us** (5.4x) | 77.7 -> **7.8 ms** (**10.0x**) | 1x | 19.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,391** (24x) | **7,865** (7.9x) | **740** (1.18x) MB/s | 322 MB/s | 99.1 -> **16.9 us** (5.8x) | 141.7 -> **13.7 ms** (**10x**) | 1x | 66.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,473** (21x) | **64,169** (17x) | **1,478** (2.0x) MB/s | 2,713 MB/s | 33.4 -> **4.8 us** (6.9x) | 10.5 -> **1.4 ms** (**7.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,683** (47x) | **12,598** (4.3x) | **876** (1.24x) MB/s | 2,374 MB/s | 51.9 -> **8.2 us** (6.3x) | 14.9 -> **1.9 ms** (**7.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,222** (17x) | **8,081** (6.2x) | **1,033** (1.7x) MB/s | 853 MB/s | 60.3 -> **12.3 us** (4.9x) | 44.7 -> **6.8 ms** (**6.5x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,677** (18x) | **46,118** (14x) | **1,299** (1.9x) MB/s | 553 MB/s | 75.1 -> **19.1 us** (3.9x) | 412.0 -> **32.9 ms** (**13x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 36.1x -> 24.4x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 8.9ms -> 13.7ms
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 22.1x -> 17.5x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 20.7ms -> 32.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,677 MB/s**, SSE2 `find_byte` **46,118 MB/s**, statcache **75.1 -> 19.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **412.0 ms** to **32.9 ms** (**12.5x faster**, saving **758.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 655 ms | 146 ms | 468 ms | `ccache`: 148 ms · `sccache`: 166 ms | **175 ms** (2.7x) | **3.8 ms** (125x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 187 ms | 70 ms | 191 ms | `sccache`: 177 ms | **74 ms** (2.6x) | **4.7 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4614 ms | 4431 ms | 4614 ms | Gradle `--build-cache`: 4185 ms | — | **3.9 ms** (1177x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 373 ms | 135 ms | 368 ms | `ccache`: 133 ms · `sccache`: 148 ms | **163 ms** (2.3x) | **5.7 ms** (65x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 225 ms | 101 ms | 228 ms | `sccache`: 199 ms | **77 ms** (2.9x) | **5.4 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5008 ms | 4994 ms | 5008 ms | Gradle `--build-cache`: 4714 ms | — | **4.3 ms** (1170x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 343 ms | 96 ms | 339 ms | `ccache`: 102 ms · `sccache`: 115 ms | **95 ms** (3.6x) | **0.8 ms** (414x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 50 ms | 133 ms | `sccache`: 112 ms | **32 ms** (4.1x) | **1.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3893 ms | 3615 ms | 3893 ms | Gradle `--build-cache`: 3224 ms | — | **0.8 ms** (4748x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 129 ms | 353 ms | `ccache`: 129 ms · `sccache`: 144 ms | **118 ms** (3.0x) | **1.2 ms** (305x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 225 ms | 99 ms | 225 ms | `sccache`: 190 ms | **45 ms** (5.0x) | **1.7 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4625 ms | 4510 ms | 4625 ms | Gradle `--build-cache`: 4256 ms | — | **1.2 ms** (3953x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 906 ms | 224 ms | 907 ms | `ccache`: 396 ms · `sccache`: 320 ms | **318 ms** (2.8x) | **4.1 ms** (220x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 698 ms | 241 ms | 583 ms | `sccache`: 512 ms | **204 ms** (2.9x) | **4.5 ms** (131x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7388 ms | 7473 ms | 7388 ms | Gradle `--build-cache`: 5321 ms | — | **2.6 ms** (2799x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1766 ms | 232 ms | 1814 ms | `ccache`: 319 ms · `sccache`: 811 ms | **350 ms** (5.2x) | **8.2 ms** (222x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 453 ms | 199 ms | 452 ms | `sccache`: 585 ms | **186 ms** (2.4x) | **6.3 ms** (71x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7001 ms | 6778 ms | 7001 ms | Gradle `--build-cache`: 6321 ms | — | **9.2 ms** (762x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **214**.
