# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2460b02`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,936** (21x) | **19,567** (17x) | **1,325** (1.8x) MB/s | 320 MB/s | 124.6 -> **21.1 us** (5.9x) | 113.6 -> **9.3 ms** (**12x**) | 1x | 21.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,376** (24x) | **7,802** (8.0x) | **737** (1.23x) MB/s | 305 MB/s | 176.4 -> **15.0 us** (12x) | 164.6 -> **14.7 ms** (**11x**) | 1x | 55.3 MiB |
| **Linux x64 (GCC)** | ASM | **10,401** (21x) | **64,220** (16x) | **1,450** (3.3x) MB/s | 2,508 MB/s | 43.8 -> **8.6 us** (5.1x) | 19.1 -> **2.0 ms** (**9.7x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,021** (48x) | **12,546** (4.0x) | **879** (1.24x) MB/s | 2,451 MB/s | 48.9 -> **6.2 us** (7.8x) | 23.1 -> **1.8 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **8,108** (24x) | **17,910** (5.9x) | **1,297** (1.6x) MB/s | 443 MB/s | 51.2 -> **13.0 us** (3.9x) | 22.9 -> **4.2 ms** (**5.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,857** (19x) | **42,766** (13x) | **1,228** (1.9x) MB/s | 539 MB/s | 79.0 -> **25.4 us** (3.1x) | 413.7 -> **33.0 ms** (**13x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.9x -> 20.5x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.6ms -> 9.3ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,857 MB/s**, SSE2 `find_byte` **42,766 MB/s**, statcache **79.0 -> 25.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **413.7 ms** to **33.0 ms** (**12.5x faster**, saving **761.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 501 ms | 141 ms | 504 ms | `ccache`: 154 ms | **320 ms** (1.6x) | **2.8 ms** (179x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 174 ms | 65 ms | 169 ms | `sccache`: n/a | **101 ms** (1.7x) | **3.9 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4209 ms | 4055 ms | 4209 ms | Gradle `--build-cache`: 3851 ms | — | **3.0 ms** (1403x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 443 ms | 134 ms | 405 ms | `ccache`: 131 ms | **285 ms** (1.42x) | **4.0 ms** (102x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 227 ms | 103 ms | 224 ms | `sccache`: n/a | **125 ms** (1.8x) | **4.9 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4742 ms | 4581 ms | 4742 ms | Gradle `--build-cache`: 4282 ms | — | **3.9 ms** (1216x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 382 ms | 136 ms | 370 ms | `ccache`: 130 ms | **137 ms** (2.7x) | **1.1 ms** (346x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 166 ms | 63 ms | 167 ms | `sccache`: 158 ms | **77 ms** (2.2x) | **1.9 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3742 ms | 3421 ms | 3742 ms | Gradle `--build-cache`: 3274 ms | — | **1.3 ms** (2793x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 350 ms | 130 ms | 345 ms | `ccache`: 151 ms | **135 ms** (2.5x) | **1.0 ms** (335x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 213 ms | 97 ms | 210 ms | `sccache`: 185 ms | **109 ms** (1.9x) | **1.8 ms** (119x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4645 ms | 4594 ms | 4645 ms | Gradle `--build-cache`: 4198 ms | — | **1.2 ms** (3970x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 519 ms | 125 ms | 560 ms | `ccache`: 216 ms | **234 ms** (2.4x) | **10.6 ms** (53x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 330 ms | 128 ms | 324 ms | `sccache`: 404 ms | **307 ms** (1.06x) | **2.4 ms** (133x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3679 ms | 3542 ms | 3679 ms | Gradle `--build-cache`: 3728 ms | — | **2.7 ms** (1378x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1741 ms | 258 ms | 1826 ms | `ccache`: 341 ms | **1812 ms** (1.01x) | **6.4 ms** (286x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 443 ms | 204 ms | 438 ms | `sccache`: n/a | **275 ms** (1.6x) | **6.1 ms** (72x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6848 ms | 6690 ms | 6848 ms | Gradle `--build-cache`: 8055 ms | — | **9.8 ms** (700x) |

Total archived runs in [`history.json`](history.json): **66**.
