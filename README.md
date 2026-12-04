# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5743136`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,716** (21x) | **32,285** (16x) | **1,384** (2.9x) MB/s | 494 MB/s | 113.8 -> **13.9 us** (8.2x) | 93.5 -> **7.3 ms** (**13x**) | 1x | 27.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,419** (24x) | **8,149** (8.1x) | **739** (1.24x) MB/s | 300 MB/s | 158.7 -> **10.4 us** (15x) | 142.6 -> **12.4 ms** (**12x**) | 1x | 53.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,655** (21x) | **61,901** (17x) | **1,483** (2.0x) MB/s | 2,880 MB/s | 31.2 -> **3.0 us** (10x) | 10.2 -> **1.4 ms** (**7.4x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,084** (48x) | **12,641** (4.3x) | **876** (1.24x) MB/s | 2,527 MB/s | 48.3 -> **3.9 us** (12x) | 16.0 -> **2.0 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,540** (19x) | **11,917** (5.4x) | **1,128** (1.6x) MB/s | 1,243 MB/s | 63.2 -> **12.4 us** (5.1x) | 34.0 -> **6.7 ms** (**5.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,955** (19x) | **46,620** (26x) | **1,291** (2.0x) MB/s | 478 MB/s | 76.9 -> **18.2 us** (4.2x) | 512.9 -> **32.8 ms** (**16x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.0ms -> 6.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,955 MB/s**, SSE2 `find_byte` **46,620 MB/s**, statcache **76.9 -> 18.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **512.9 ms** to **32.8 ms** (**15.6x faster**, saving **960.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 409 ms | 140 ms | 376 ms | `ccache`: 144 ms · `sccache`: 153 ms | **176 ms** (2.1x) | **2.6 ms** (144x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 203 ms | 92 ms | 185 ms | `sccache`: 241 ms | **158 ms** (1.17x) | **3.9 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4494 ms | 4649 ms | 4494 ms | Gradle `--build-cache`: 3796 ms | — | **3.0 ms** (1473x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 372 ms | 137 ms | 367 ms | `ccache`: 132 ms · `sccache`: 149 ms | **169 ms** (2.2x) | **3.9 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 224 ms | 101 ms | 228 ms | `sccache`: 203 ms | **157 ms** (1.45x) | **5.5 ms** (41x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4859 ms | 4773 ms | 4859 ms | Gradle `--build-cache`: 4397 ms | — | **3.9 ms** (1246x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 96 ms | 345 ms | `ccache`: 98 ms · `sccache`: 110 ms | **91 ms** (3.8x) | **0.7 ms** (479x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 50 ms | 137 ms | `sccache`: 118 ms | **69 ms** (2.0x) | **1.6 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4017 ms | 3889 ms | 4017 ms | Gradle `--build-cache`: 4109 ms | — | **0.9 ms** (4463x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 365 ms | 578 ms | 364 ms | `ccache`: 135 ms · `sccache`: 148 ms | **127 ms** (2.9x) | **1.1 ms** (340x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 230 ms | 102 ms | 227 ms | `sccache`: 201 ms | **132 ms** (1.7x) | **1.8 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4775 ms | 4666 ms | 4775 ms | Gradle `--build-cache`: 4357 ms | — | **1.2 ms** (3914x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 937 ms | 239 ms | 719 ms | `ccache`: 300 ms · `sccache`: 308 ms | **280 ms** (2.6x) | **3.2 ms** (227x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 462 ms | 163 ms | 500 ms | `sccache`: 490 ms | **390 ms** (1.28x) | **2.7 ms** (186x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5699 ms | 5412 ms | 5699 ms | Gradle `--build-cache`: 5073 ms | — | **3.4 ms** (1662x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1819 ms | 276 ms | 1745 ms | `ccache`: 348 ms · `sccache`: 1194 ms | **318 ms** (5.5x) | **5.7 ms** (309x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 472 ms | 210 ms | 467 ms | `sccache`: 635 ms | **340 ms** (1.37x) | **7.1 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6752 ms | 6490 ms | 6752 ms | Gradle `--build-cache`: 6239 ms | — | **9.5 ms** (711x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **128**.
