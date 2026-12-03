# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`979a9c6`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,496** (26x) | **22,461** (18x) | **1,317** (1.9x) MB/s | 504 MB/s | 102.6 -> **10.4 us** (9.9x) | 62.9 -> **6.2 ms** (**10x**) | 1x | 22.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,486** (24x) | **7,346** (7.4x) | **732** (1.24x) MB/s | 288 MB/s | 194.3 -> **17.6 us** (11x) | 152.6 -> **13.0 ms** (**12x**) | 1x | 50.9 MiB |
| **Linux x64 (GCC)** | ASM | **8,925** (20x) | **46,404** (13x) | **1,536** (2.1x) MB/s | 2,249 MB/s | 42.7 -> **10.5 us** (4.1x) | 15.0 -> **2.3 ms** (**6.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,130** (46x) | **12,504** (4.2x) | **877** (1.24x) MB/s | 2,222 MB/s | 49.4 -> **6.2 us** (8.0x) | 16.3 -> **2.0 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,139** (28x) | **14,815** (5.7x) | **1,002** (1.7x) MB/s | 404 MB/s | 177.2 -> **35.0 us** (5.1x) | 73.2 -> **9.1 ms** (**8.0x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,067** (21x) | **38,156** (22x) | **1,470** (2.0x) MB/s | 598 MB/s | 87.1 -> **32.5 us** (2.7x) | 463.8 -> **29.9 ms** (**16x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.7ms -> 9.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,067 MB/s**, SSE2 `find_byte` **38,156 MB/s**, statcache **87.1 -> 32.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **463.8 ms** to **29.9 ms** (**15.5x faster**, saving **867.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 709 ms | 106 ms | 351 ms | `ccache`: 105 ms · `sccache`: 117 ms | **236 ms** (1.49x) | **2.3 ms** (152x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 53 ms | 144 ms | `sccache`: 122 ms | **91 ms** (1.6x) | **3.5 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4009 ms | 3811 ms | 4009 ms | Gradle `--build-cache`: 3648 ms | — | **2.1 ms** (1937x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 399 ms | 144 ms | 388 ms | `ccache`: 142 ms · `sccache`: 163 ms | **306 ms** (1.27x) | **4.7 ms** (83x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 251 ms | 112 ms | 250 ms | `sccache`: 229 ms | **185 ms** (1.35x) | **6.2 ms** (40x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5688 ms | 5549 ms | 5688 ms | Gradle `--build-cache`: 5136 ms | — | **5.1 ms** (1107x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 438 ms | 142 ms | 434 ms | `ccache`: 144 ms · `sccache`: 158 ms | **164 ms** (2.6x) | **1.3 ms** (326x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 170 ms | 66 ms | 175 ms | `sccache`: 165 ms | **98 ms** (1.8x) | **2.2 ms** (79x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4441 ms | 4752 ms | 4441 ms | Gradle `--build-cache`: 3902 ms | — | **1.5 ms** (2981x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 140 ms | 378 ms | `ccache`: 437 ms · `sccache`: 153 ms | **140 ms** (2.7x) | **1.1 ms** (334x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 235 ms | 106 ms | 237 ms | `sccache`: 210 ms | **137 ms** (1.7x) | **1.9 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5074 ms | 5087 ms | 5074 ms | Gradle `--build-cache`: 4620 ms | — | **1.3 ms** (3934x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1026 ms | 220 ms | 894 ms | `ccache`: 286 ms · `sccache`: 272 ms | **378 ms** (2.4x) | **2.5 ms** (361x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 493 ms | 158 ms | 402 ms | `sccache`: 433 ms | **277 ms** (1.45x) | **8.1 ms** (50x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4415 ms | 9353 ms | 4415 ms | Gradle `--build-cache`: 7430 ms | — | **6.2 ms** (717x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1614 ms | 229 ms | 1639 ms | `ccache`: 670 ms · `sccache`: 1109 ms | **560 ms** (2.9x) | **7.5 ms** (219x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 455 ms | 237 ms | 456 ms | `sccache`: 663 ms | **423 ms** (1.08x) | **6.7 ms** (68x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6119 ms | 5969 ms | 6119 ms | Gradle `--build-cache`: 5494 ms | — | **11.5 ms** (533x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **123**.
