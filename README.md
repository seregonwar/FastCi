# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`231c58c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,062** (21x) | **20,118** (17x) | **1,288** (1.8x) MB/s | 449 MB/s | 80.3 -> **17.0 us** (4.7x) | 89.5 -> **7.5 ms** (**12x**) | 1x | 24.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,283** (38x) | **12,052** (8.6x) | **937** (1.18x) MB/s | 453 MB/s | 76.6 -> **11.5 us** (6.7x) | 100.9 -> **6.5 ms** (**16x**) | 1x | 58.9 MiB |
| **Linux x64 (GCC)** | ASM | **10,899** (20x) | **67,786** (16x) | **1,468** (3.1x) MB/s | 2,773 MB/s | 39.7 -> **7.4 us** (5.3x) | 12.7 -> **1.9 ms** (**6.7x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,988** (46x) | **12,569** (4.3x) | **877** (1.24x) MB/s | 2,227 MB/s | 52.5 -> **8.3 us** (6.3x) | 18.0 -> **2.3 ms** (**8.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,727** (23x) | **17,192** (5.9x) | **1,246** (1.7x) MB/s | 1,473 MB/s | 54.3 -> **11.8 us** (4.6x) | 30.9 -> **5.0 ms** (**6.2x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,407** (20x) | **49,020** (13x) | **1,375** (3.0x) MB/s | 726 MB/s | 69.3 -> **18.2 us** (3.8x) | 743.1 -> **26.8 ms** (**28x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,407 MB/s**, SSE2 `find_byte` **49,020 MB/s**, statcache **69.3 -> 18.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **743.1 ms** to **26.8 ms** (**27.7x faster**, saving **1432.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 458 ms | 144 ms | 437 ms | `ccache`: 144 ms · `sccache`: 160 ms | **171 ms** (2.6x) | **3.9 ms** (111x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 179 ms | 72 ms | 175 ms | `sccache`: 163 ms | **126 ms** (1.39x) | **5.0 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4299 ms | 4419 ms | 4299 ms | Gradle `--build-cache`: 3951 ms | — | **3.7 ms** (1168x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 233 ms | 77 ms | 228 ms | `ccache`: 74 ms · `sccache`: 84 ms | **96 ms** (2.4x) | **3.8 ms** (60x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 142 ms | 65 ms | 139 ms | `sccache`: 131 ms | **47 ms** (3.0x) | **3.6 ms** (39x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2530 ms | 2444 ms | 2530 ms | Gradle `--build-cache`: 2300 ms | — | **3.2 ms** (778x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 346 ms | 118 ms | 338 ms | `ccache`: 120 ms · `sccache`: 131 ms | **119 ms** (2.8x) | **1.3 ms** (262x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 150 ms | 59 ms | 154 ms | `sccache`: 142 ms | **41 ms** (3.8x) | **1.7 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3477 ms | 3172 ms | 3477 ms | Gradle `--build-cache`: 3123 ms | — | **1.4 ms** (2398x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 397 ms | 144 ms | 395 ms | `ccache`: 142 ms · `sccache`: 165 ms | **134 ms** (2.9x) | **1.4 ms** (291x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 256 ms | 114 ms | 258 ms | `sccache`: 235 ms | **52 ms** (4.9x) | **1.9 ms** (137x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5557 ms | 5478 ms | 5557 ms | Gradle `--build-cache`: 5073 ms | — | **1.3 ms** (4210x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 657 ms | 131 ms | 573 ms | `ccache`: 227 ms · `sccache`: 209 ms | **210 ms** (2.7x) | **2.5 ms** (231x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 565 ms | 201 ms | 473 ms | `sccache`: 447 ms | **144 ms** (3.3x) | **3.6 ms** (133x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5573 ms | 4693 ms | 5573 ms | Gradle `--build-cache`: 4329 ms | — | **2.6 ms** (2103x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1850 ms | 212 ms | 1605 ms | `ccache`: 294 ms · `sccache`: 717 ms | **227 ms** (7.1x) | **5.3 ms** (303x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 413 ms | 181 ms | 404 ms | `sccache`: 482 ms | **151 ms** (2.7x) | **4.9 ms** (82x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4954 ms | 4882 ms | 4954 ms | Gradle `--build-cache`: 4490 ms | — | **7.9 ms** (626x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **210**.
