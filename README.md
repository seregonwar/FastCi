# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a8d9028`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,530** (26x) | **22,123** (18x) | **1,313** (1.9x) MB/s | 490 MB/s | 102.5 -> **8.4 us** (12x) | 60.0 -> **6.5 ms** (**9.2x**) | 1x | 25.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,638** (25x) | **7,929** (7.9x) | **741** (1.21x) MB/s | 298 MB/s | 172.1 -> **13.5 us** (13x) | 127.0 -> **10.8 ms** (**12x**) | 1x | 47.1 MiB |
| **Linux x64 (GCC)** | ASM | **9,399** (21x) | **61,777** (17x) | **1,477** (2.0x) MB/s | 2,524 MB/s | 33.7 -> **4.9 us** (6.9x) | 11.3 -> **1.5 ms** (**7.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,497** (47x) | **12,603** (4.0x) | **877** (1.24x) MB/s | 2,407 MB/s | 52.2 -> **8.1 us** (6.4x) | 16.4 -> **2.2 ms** (**7.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,101** (22x) | **16,173** (6.0x) | **1,144** (2.0x) MB/s | 946 MB/s | 63.7 -> **15.7 us** (4.1x) | 33.3 -> **5.4 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,016** (21x) | **33,822** (12x) | **1,219** (2.1x) MB/s | 460 MB/s | 118.6 -> **35.9 us** (3.3x) | 490.2 -> **50.4 ms** (**9.7x**) | 2x | 5.8 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,016 MB/s**, SSE2 `find_byte` **33,822 MB/s**, statcache **118.6 -> 35.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **490.2 ms** to **50.4 ms** (**9.7x faster**, saving **879.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 461 ms | 101 ms | 356 ms | `ccache`: 106 ms · `sccache`: 120 ms | **129 ms** (2.8x) | **2.3 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 148 ms | 56 ms | 142 ms | `sccache`: 127 ms | **96 ms** (1.48x) | **3.3 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4201 ms | 4009 ms | 4201 ms | Gradle `--build-cache`: 3354 ms | — | **2.3 ms** (1842x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 552 ms | 132 ms | 345 ms | `ccache`: 127 ms · `sccache`: 151 ms | **171 ms** (2.0x) | **4.2 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 224 ms | 102 ms | 223 ms | `sccache`: 265 ms | **217 ms** (1.03x) | **5.5 ms** (40x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5193 ms | 4982 ms | 5193 ms | Gradle `--build-cache`: 4580 ms | — | **3.7 ms** (1388x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 112 ms | 363 ms | `ccache`: 110 ms · `sccache`: 122 ms | **104 ms** (3.5x) | **0.9 ms** (407x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 156 ms | 57 ms | 155 ms | `sccache`: 134 ms | **84 ms** (1.8x) | **1.7 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4418 ms | 3959 ms | 4418 ms | Gradle `--build-cache`: 3939 ms | — | **0.8 ms** (5260x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 192 ms | 374 ms | `ccache`: 136 ms · `sccache`: 156 ms | **128 ms** (2.9x) | **1.3 ms** (290x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 107 ms | 236 ms | `sccache`: 208 ms | **138 ms** (1.7x) | **1.9 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5493 ms | 5145 ms | 5493 ms | Gradle `--build-cache`: 4624 ms | — | **1.2 ms** (4466x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 906 ms | 216 ms | 581 ms | `ccache`: 215 ms · `sccache`: 204 ms | **251 ms** (2.3x) | **2.3 ms** (252x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 382 ms | 161 ms | 387 ms | `sccache`: 437 ms | **338 ms** (1.14x) | **2.6 ms** (146x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7993 ms | 8013 ms | 7993 ms | Gradle `--build-cache`: 7130 ms | — | **4.1 ms** (1931x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2266 ms | 284 ms | 2269 ms | `ccache`: 452 ms · `sccache`: 1647 ms | **367 ms** (6.2x) | **10.0 ms** (228x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 576 ms | 261 ms | 553 ms | `sccache`: 773 ms | **394 ms** (1.40x) | **9.0 ms** (61x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8274 ms | 8152 ms | 8274 ms | Gradle `--build-cache`: 7591 ms | — | **17.6 ms** (471x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **138**.
