# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`eb9fe23`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,969** (21x) | **16,144** (16x) | **1,044** (1.8x) MB/s | 345 MB/s | 106.6 -> **18.6 us** (5.7x) | 91.8 -> **8.7 ms** (**11x**) | 1x | 24.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,418** (24x) | **7,900** (7.9x) | **739** (1.22x) MB/s | 296 MB/s | 103.1 -> **17.4 us** (5.9x) | 140.3 -> **11.0 ms** (**13x**) | 1x | 50.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,523** (21x) | **61,888** (17x) | **1,483** (2.0x) MB/s | 2,647 MB/s | 33.6 -> **4.7 us** (7.2x) | 10.3 -> **1.3 ms** (**7.8x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,971** (53x) | **16,658** (5.5x) | **1,011** (1.26x) MB/s | 3,075 MB/s | 42.7 -> **6.3 us** (6.8x) | 9.2 -> **1.2 ms** (**7.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,583** (21x) | **16,644** (6.4x) | **990** (1.7x) MB/s | 849 MB/s | 55.5 -> **12.2 us** (4.6x) | 32.8 -> **6.3 ms** (**5.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,143** (21x) | **57,279** (15x) | **1,364** (3.1x) MB/s | 717 MB/s | 68.6 -> **17.8 us** (3.9x) | 385.8 -> **22.9 ms** (**17x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.4ms -> 8.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,143 MB/s**, SSE2 `find_byte` **57,279 MB/s**, statcache **68.6 -> 17.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **385.8 ms** to **22.9 ms** (**16.9x faster**, saving **725.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 560 ms | 158 ms | 544 ms | `ccache`: 162 ms · `sccache`: 180 ms | **181 ms** (3.0x) | **4.7 ms** (115x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 196 ms | 74 ms | 195 ms | `sccache`: 181 ms | **77 ms** (2.5x) | **5.5 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5504 ms | 5494 ms | 5504 ms | Gradle `--build-cache`: 4958 ms | — | **4.2 ms** (1295x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 448 ms | 135 ms | 354 ms | `ccache`: 132 ms · `sccache`: 149 ms | **154 ms** (2.3x) | **4.5 ms** (78x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 105 ms | 232 ms | `sccache`: 212 ms | **79 ms** (2.9x) | **5.5 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4933 ms | 4834 ms | 4933 ms | Gradle `--build-cache`: 4525 ms | — | **4.6 ms** (1070x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 343 ms | 95 ms | 342 ms | `ccache`: 102 ms · `sccache`: 115 ms | **83 ms** (4.1x) | **0.8 ms** (412x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 51 ms | 138 ms | `sccache`: 120 ms | **36 ms** (3.9x) | **1.6 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4056 ms | 3739 ms | 4056 ms | Gradle `--build-cache`: 3390 ms | — | **0.8 ms** (4829x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 244 ms | 80 ms | 233 ms | `ccache`: 77 ms · `sccache`: 86 ms | **130 ms** (1.8x) | **0.9 ms** (271x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 148 ms | 69 ms | 147 ms | `sccache`: 130 ms | **31 ms** (4.8x) | **1.2 ms** (118x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2582 ms | 2524 ms | 2582 ms | Gradle `--build-cache`: 2330 ms | — | **0.9 ms** (2806x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 800 ms | 239 ms | 792 ms | `ccache`: 251 ms · `sccache`: 313 ms | **166 ms** (4.8x) | **1.8 ms** (435x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 447 ms | 158 ms | 447 ms | `sccache`: 410 ms | **185 ms** (2.4x) | **3.5 ms** (128x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6027 ms | 4654 ms | 6027 ms | Gradle `--build-cache`: 5270 ms | — | **2.4 ms** (2491x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1313 ms | 182 ms | 1333 ms | `ccache`: 244 ms · `sccache`: 655 ms | **194 ms** (6.9x) | **3.4 ms** (398x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 353 ms | 155 ms | 340 ms | `sccache`: 469 ms | **151 ms** (2.3x) | **2.8 ms** (123x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5180 ms | 5063 ms | 5180 ms | Gradle `--build-cache`: 4298 ms | — | **3.7 ms** (1392x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **219**.
