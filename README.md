# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`bc55913`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,619** (21x) | **32,458** (16x) | **1,332** (3.0x) MB/s | 651 MB/s | 68.0 -> **13.3 us** (5.1x) | 74.0 -> **4.2 ms** (**18x**) | 1x | 16.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,426** (24x) | **7,972** (8.0x) | **737** (1.20x) MB/s | 313 MB/s | 94.2 -> **14.3 us** (6.6x) | 130.7 -> **10.6 ms** (**12x**) | 1x | 51.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,841** (20x) | **40,878** (17x) | **1,276** (2.2x) MB/s | 1,854 MB/s | 47.0 -> **9.4 us** (5.0x) | 19.9 -> **2.8 ms** (**7.2x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,760** (53x) | **16,606** (5.5x) | **1,009** (1.25x) MB/s | 2,892 MB/s | 42.4 -> **6.4 us** (6.6x) | 138.1 -> **1.2 ms** (**112x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,309** (20x) | **13,970** (5.9x) | **956** (1.9x) MB/s | 812 MB/s | 78.3 -> **14.8 us** (5.3x) | 55.0 -> **8.6 ms** (**6.4x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,071** (21x) | **44,860** (13x) | **1,466** (2.0x) MB/s | 613 MB/s | 72.6 -> **21.9 us** (3.3x) | 442.0 -> **30.1 ms** (**15x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.6x -> 20.9x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,071 MB/s**, SSE2 `find_byte` **44,860 MB/s**, statcache **72.6 -> 21.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **442.0 ms** to **30.1 ms** (**14.7x faster**, saving **823.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 356 ms | 116 ms | 365 ms | `ccache`: 123 ms · `sccache`: 133 ms | **144 ms** (2.5x) | **2.3 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 150 ms | 61 ms | 156 ms | `sccache`: 143 ms | **98 ms** (1.6x) | **3.1 ms** (51x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3474 ms | 3301 ms | 3474 ms | Gradle `--build-cache`: 2920 ms | — | **2.6 ms** (1336x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 375 ms | 136 ms | 375 ms | `ccache`: 134 ms · `sccache`: 154 ms | **170 ms** (2.2x) | **5.3 ms** (70x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 240 ms | 107 ms | 241 ms | `sccache`: 207 ms | **74 ms** (3.3x) | **4.3 ms** (56x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4742 ms | 4535 ms | 4742 ms | Gradle `--build-cache`: 4371 ms | — | **3.7 ms** (1275x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 545 ms | 160 ms | 551 ms | `ccache`: 163 ms · `sccache`: 186 ms | **152 ms** (3.6x) | **1.4 ms** (383x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 196 ms | 76 ms | 203 ms | `sccache`: 189 ms | **55 ms** (3.7x) | **2.4 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5456 ms | 5303 ms | 5456 ms | Gradle `--build-cache`: 5229 ms | — | **1.7 ms** (3210x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 259 ms | 89 ms | 255 ms | `ccache`: 86 ms · `sccache`: 95 ms | **78 ms** (3.3x) | **0.9 ms** (293x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 162 ms | 75 ms | 161 ms | `sccache`: 144 ms | **42 ms** (3.9x) | **1.3 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2804 ms | 2711 ms | 2804 ms | Gradle `--build-cache`: 2569 ms | — | **0.8 ms** (3339x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 847 ms | 187 ms | 917 ms | `ccache`: 310 ms · `sccache`: 272 ms | **218 ms** (4.2x) | **2.1 ms** (432x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 472 ms | 233 ms | 564 ms | `sccache`: 539 ms | **190 ms** (3.0x) | **8.4 ms** (67x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4784 ms | 4728 ms | 4784 ms | Gradle `--build-cache`: 4209 ms | — | **3.0 ms** (1611x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1892 ms | 231 ms | 1712 ms | `ccache`: 324 ms · `sccache`: 737 ms | **244 ms** (7.0x) | **6.2 ms** (277x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 405 ms | 467 ms | 469 ms | `sccache`: 539 ms | **182 ms** (2.6x) | **6.2 ms** (76x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6252 ms | 5958 ms | 6252 ms | Gradle `--build-cache`: 5576 ms | — | **10.5 ms** (594x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **187**.
