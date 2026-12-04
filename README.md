# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`c8e532c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,039** (21x) | **18,279** (16x) | **1,307** (1.8x) MB/s | 466 MB/s | 129.5 -> **16.0 us** (8.1x) | 119.1 -> **7.9 ms** (**15x**) | 1x | 23.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **13,401** (36x) | **12,037** (8.7x) | **936** (1.18x) MB/s | 420 MB/s | 134.0 -> **10.8 us** (12x) | 111.9 -> **9.3 ms** (**12x**) | 1x | 59.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,376** (21x) | **64,240** (17x) | **1,467** (2.0x) MB/s | 2,658 MB/s | 34.7 -> **4.8 us** (7.2x) | 10.6 -> **1.4 ms** (**7.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,156** (46x) | **12,590** (4.0x) | **870** (1.23x) MB/s | 2,274 MB/s | 53.1 -> **8.6 us** (6.2x) | 18.8 -> **2.2 ms** (**8.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,190** (22x) | **16,371** (5.9x) | **1,106** (1.6x) MB/s | 888 MB/s | 57.7 -> **13.3 us** (4.3x) | 51.0 -> **7.3 ms** (**6.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,096** (21x) | **45,784** (14x) | **1,471** (2.0x) MB/s | 588 MB/s | 77.6 -> **22.6 us** (3.4x) | 427.3 -> **29.2 ms** (**15x**) | 2x | 5.9 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,096 MB/s**, SSE2 `find_byte` **45,784 MB/s**, statcache **77.6 -> 22.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **427.3 ms** to **29.2 ms** (**14.6x faster**, saving **796.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 533 ms | 148 ms | 440 ms | `ccache`: 154 ms · `sccache`: 162 ms | **172 ms** (2.6x) | **3.3 ms** (135x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 180 ms | 69 ms | 179 ms | `sccache`: 169 ms | **129 ms** (1.39x) | **4.0 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4614 ms | 4229 ms | 4614 ms | Gradle `--build-cache`: 4067 ms | — | **3.2 ms** (1437x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 419 ms | 92 ms | 263 ms | `ccache`: 93 ms · `sccache`: 104 ms | **114 ms** (2.3x) | **3.6 ms** (73x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 170 ms | 282 ms | 168 ms | `sccache`: 161 ms | **124 ms** (1.35x) | **3.4 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2878 ms | 2860 ms | 2878 ms | Gradle `--build-cache`: 2665 ms | — | **2.7 ms** (1070x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 347 ms | 102 ms | 347 ms | `ccache`: 104 ms · `sccache`: 115 ms | **97 ms** (3.6x) | **0.8 ms** (414x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 50 ms | 138 ms | `sccache`: 119 ms | **71 ms** (1.9x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3675 ms | 3543 ms | 3675 ms | Gradle `--build-cache`: 3281 ms | — | **0.8 ms** (4594x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 391 ms | 141 ms | 403 ms | `ccache`: 135 ms · `sccache`: 149 ms | **124 ms** (3.3x) | **1.2 ms** (325x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 103 ms | 225 ms | `sccache`: 199 ms | **135 ms** (1.7x) | **1.9 ms** (115x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5012 ms | 5024 ms | 5012 ms | Gradle `--build-cache`: 4532 ms | — | **1.4 ms** (3580x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1123 ms | 309 ms | 1292 ms | `ccache`: 394 ms · `sccache`: 349 ms | **405 ms** (3.2x) | **2.5 ms** (511x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 703 ms | 292 ms | 606 ms | `sccache`: 496 ms | **370 ms** (1.6x) | **3.5 ms** (174x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7804 ms | 6978 ms | 7804 ms | Gradle `--build-cache`: 5520 ms | — | **17.3 ms** (450x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1733 ms | 549 ms | 1611 ms | `ccache`: 612 ms · `sccache`: 1125 ms | **313 ms** (5.1x) | **6.3 ms** (254x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 569 ms | 225 ms | 644 ms | `sccache`: 573 ms | **301 ms** (2.1x) | **6.2 ms** (103x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6077 ms | 6295 ms | 6077 ms | Gradle `--build-cache`: 5660 ms | — | **310.5 ms** (20x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **142**.
