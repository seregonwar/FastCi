# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`be5938e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,576** (26x) | **22,958** (19x) | **1,316** (1.9x) MB/s | 483 MB/s | 87.3 -> **1.0 us** (86x) | 66.9 -> **5.5 ms** (**12x**) | 1x | 20.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,168** (24x) | **7,485** (7.6x) | **735** (1.22x) MB/s | 278 MB/s | 160.2 -> **1.4 us** (115x) | 165.6 -> **13.1 ms** (**13x**) | 1x | 55.2 MiB |
| **Linux x64 (GCC)** | ASM | **11,244** (21x) | **68,613** (16x) | **1,534** (3.2x) MB/s | 2,742 MB/s | 33.7 -> **1.0 us** (33x) | 18.4 -> **1.8 ms** (**10x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,384** (47x) | **12,676** (4.3x) | **877** (1.24x) MB/s | 2,456 MB/s | 44.1 -> **0.7 us** (65x) | 18.6 -> **1.8 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,238** (29x) | **15,171** (5.9x) | **1,019** (1.7x) MB/s | 814 MB/s | 75.4 -> **2.7 us** (28x) | 48.1 -> **5.5 ms** (**8.7x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,669** (21x) | **58,083** (14x) | **1,416** (3.1x) MB/s | 755 MB/s | 51.4 -> **2.8 us** (18x) | 411.8 -> **25.9 ms** (**16x**) | 2x | 5.5 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,669 MB/s**, SSE2 `find_byte` **58,083 MB/s**, statcache **51.4 -> 2.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **411.8 ms** to **25.9 ms** (**15.9x faster**, saving **771.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 534 ms | 97 ms | 342 ms | `ccache`: 101 ms | **113 ms** (3.0x) | **1.8 ms** (192x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 50 ms | 137 ms | `sccache`: n/a | **61 ms** (2.3x) | **3.2 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3586 ms | 3788 ms | 3586 ms | Gradle `--build-cache`: 3655 ms | — | **2.1 ms** (1691x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 392 ms | 146 ms | 392 ms | `ccache`: 145 ms | **178 ms** (2.2x) | **3.6 ms** (108x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 249 ms | 109 ms | 249 ms | `sccache`: n/a | **81 ms** (3.1x) | **4.6 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5359 ms | 5261 ms | 5359 ms | Gradle `--build-cache`: 4829 ms | — | **3.8 ms** (1425x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 339 ms | 118 ms | 339 ms | `ccache`: 123 ms | **109 ms** (3.1x) | **0.9 ms** (386x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 57 ms | 154 ms | `sccache`: 144 ms | **50 ms** (3.1x) | **1.9 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3262 ms | 3345 ms | 3262 ms | Gradle `--build-cache`: 3063 ms | — | **1.1 ms** (2837x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 136 ms | 363 ms | `ccache`: 131 ms | **123 ms** (3.0x) | **0.9 ms** (398x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 222 ms | 104 ms | 234 ms | `sccache`: 195 ms | **54 ms** (4.4x) | **1.7 ms** (137x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4706 ms | 4600 ms | 4706 ms | Gradle `--build-cache`: 4419 ms | — | **1.1 ms** (4482x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 884 ms | 196 ms | 813 ms | `ccache`: 314 ms | **239 ms** (3.4x) | **3.5 ms** (233x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 597 ms | 215 ms | 490 ms | `sccache`: 573 ms | **226 ms** (2.2x) | **3.1 ms** (157x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5561 ms | 5348 ms | 5561 ms | Gradle `--build-cache`: 5121 ms | — | **2.9 ms** (1931x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1357 ms | 194 ms | 1259 ms | `ccache`: 271 ms | **1310 ms** (0.96x) | **3.9 ms** (322x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 343 ms | 165 ms | 348 ms | `sccache`: n/a | **126 ms** (2.8x) | **4.1 ms** (86x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4893 ms | 4602 ms | 4893 ms | Gradle `--build-cache`: 4442 ms | — | **6.7 ms** (732x) |

Total archived runs in [`history.json`](history.json): **29**.
