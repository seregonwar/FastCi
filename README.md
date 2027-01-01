# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5ec4e9d`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,662** (21x) | **29,245** (14x) | **1,336** (2.9x) MB/s | 664 MB/s | 75.8 -> **13.2 us** (5.7x) | 69.5 -> **5.4 ms** (**13x**) | 1x | 19.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,473** (24x) | **7,362** (7.3x) | **735** (1.23x) MB/s | 318 MB/s | 99.5 -> **18.9 us** (5.3x) | 137.4 -> **11.3 ms** (**12x**) | 1x | 59.3 MiB |
| **Linux x64 (GCC)** | ASM | **8,974** (21x) | **46,565** (13x) | **1,491** (2.0x) MB/s | 2,368 MB/s | 41.0 -> **8.9 us** (4.6x) | 16.5 -> **2.4 ms** (**7.0x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,711** (50x) | **12,594** (4.0x) | **876** (1.24x) MB/s | 2,359 MB/s | 52.4 -> **8.1 us** (6.4x) | 15.7 -> **1.9 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,253** (23x) | **14,101** (10x) | **750** (1.5x) MB/s | 432 MB/s | 116.0 -> **17.5 us** (6.6x) | 51.3 -> **9.4 ms** (**5.5x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,607** (19x) | **41,522** (14x) | **1,118** (1.9x) MB/s | 465 MB/s | 92.9 -> **26.0 us** (3.6x) | 482.3 -> **34.7 ms** (**14x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,607 MB/s**, SSE2 `find_byte` **41,522 MB/s**, statcache **92.9 -> 26.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **482.3 ms** to **34.7 ms** (**13.9x faster**, saving **895.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 368 ms | 124 ms | 366 ms | `ccache`: 134 ms · `sccache`: 156 ms | **183 ms** (2.0x) | **8.6 ms** (42x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 166 ms | 65 ms | 164 ms | `sccache`: 153 ms | **98 ms** (1.7x) | **8.1 ms** (20x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3805 ms | 3614 ms | 3805 ms | Gradle `--build-cache`: 3572 ms | — | **3.3 ms** (1160x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 393 ms | 135 ms | 361 ms | `ccache`: 129 ms · `sccache`: 150 ms | **152 ms** (2.4x) | **10.2 ms** (35x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 229 ms | 102 ms | 228 ms | `sccache`: 202 ms | **72 ms** (3.2x) | **9.4 ms** (24x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4772 ms | 4780 ms | 4772 ms | Gradle `--build-cache`: 4411 ms | — | **4.8 ms** (988x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 464 ms | 160 ms | 438 ms | `ccache`: 146 ms · `sccache`: 160 ms | **133 ms** (3.3x) | **5.0 ms** (87x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 175 ms | 67 ms | 193 ms | `sccache`: 165 ms | **48 ms** (4.0x) | **5.4 ms** (35x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4379 ms | 4340 ms | 4379 ms | Gradle `--build-cache`: 3994 ms | — | **1.5 ms** (2844x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 364 ms | 138 ms | 366 ms | `ccache`: 137 ms · `sccache`: 162 ms | **114 ms** (3.2x) | **4.1 ms** (90x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 106 ms | 250 ms | `sccache`: 233 ms | **51 ms** (4.9x) | **4.0 ms** (62x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5258 ms | 5339 ms | 5258 ms | Gradle `--build-cache`: 4966 ms | — | **1.3 ms** (3984x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 886 ms | 204 ms | 890 ms | `ccache`: 325 ms · `sccache`: 297 ms | **135 ms** (6.6x) | **10.8 ms** (82x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 380 ms | 144 ms | 365 ms | `sccache`: 430 ms | **178 ms** (2.1x) | **16.7 ms** (22x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6058 ms | 7570 ms | 6058 ms | Gradle `--build-cache`: 5209 ms | — | **3.0 ms** (2026x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1955 ms | 260 ms | 1966 ms | `ccache`: 349 ms · `sccache`: 898 ms | **271 ms** (7.3x) | **20.6 ms** (96x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 491 ms | 214 ms | 484 ms | `sccache`: 635 ms | **190 ms** (2.6x) | **29.2 ms** (17x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7856 ms | 7663 ms | 7856 ms | Gradle `--build-cache`: 7269 ms | — | **5.4 ms** (1466x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **230**.
