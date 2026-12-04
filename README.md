# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8e3ee06`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,525** (26x) | **23,144** (19x) | **1,272** (1.8x) MB/s | 477 MB/s | 94.1 -> **9.7 us** (9.8x) | 68.0 -> **6.0 ms** (**11x**) | 1x | 22.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,579** (25x) | **7,849** (7.9x) | **737** (1.19x) MB/s | 296 MB/s | 168.7 -> **13.4 us** (13x) | 143.6 -> **11.8 ms** (**12x**) | 1x | 49.0 MiB |
| **Linux x64 (GCC)** | ASM | **8,489** (21x) | **34,571** (10x) | **1,248** (1.9x) MB/s | 2,043 MB/s | 40.1 -> **6.3 us** (6.3x) | 14.9 -> **2.0 ms** (**7.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,122** (46x) | **12,621** (4.1x) | **877** (1.24x) MB/s | 2,385 MB/s | 52.3 -> **8.3 us** (6.3x) | 14.7 -> **2.0 ms** (**7.4x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,075** (27x) | **5,352** (4.5x) | **855** (1.5x) MB/s | 521 MB/s | 61.2 -> **13.8 us** (4.4x) | 71.7 -> **8.1 ms** (**8.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,252** (21x) | **53,144** (15x) | **1,227** (3.1x) MB/s | 688 MB/s | 75.9 -> **19.2 us** (4.0x) | 326.1 -> **22.6 ms** (**14x**) | 2x | 5.8 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 35.8x -> 24.6x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,252 MB/s**, SSE2 `find_byte` **53,144 MB/s**, statcache **75.9 -> 19.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **326.1 ms** to **22.6 ms** (**14.4x faster**, saving **606.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 669 ms | 107 ms | 357 ms | `ccache`: 105 ms · `sccache`: 116 ms | **126 ms** (2.8x) | **2.2 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 155 ms | 55 ms | 150 ms | `sccache`: 147 ms | **97 ms** (1.5x) | **3.4 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4000 ms | 3730 ms | 4000 ms | Gradle `--build-cache`: 3893 ms | — | **2.4 ms** (1695x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 381 ms | 140 ms | 377 ms | `ccache`: 136 ms · `sccache`: 154 ms | **167 ms** (2.3x) | **4.6 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 243 ms | 107 ms | 238 ms | `sccache`: 215 ms | **168 ms** (1.42x) | **5.1 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4971 ms | 5096 ms | 4971 ms | Gradle `--build-cache`: 4834 ms | — | **5.1 ms** (977x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 504 ms | 135 ms | 510 ms | `ccache`: 137 ms · `sccache`: 149 ms | **124 ms** (4.1x) | **1.0 ms** (505x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 63 ms | 177 ms | `sccache`: 153 ms | **90 ms** (2.0x) | **1.9 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5035 ms | 5064 ms | 5035 ms | Gradle `--build-cache`: 4732 ms | — | **1.0 ms** (5035x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 363 ms | 134 ms | 368 ms | `ccache`: 130 ms · `sccache`: 150 ms | **126 ms** (2.9x) | **1.2 ms** (307x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 229 ms | 103 ms | 227 ms | `sccache`: 195 ms | **130 ms** (1.7x) | **1.8 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4834 ms | 4703 ms | 4834 ms | Gradle `--build-cache`: 4403 ms | — | **1.2 ms** (4028x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1173 ms | 226 ms | 953 ms | `ccache`: 594 ms · `sccache`: 340 ms | **399 ms** (2.4x) | **2.5 ms** (375x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 777 ms | 303 ms | 594 ms | `sccache`: 522 ms | **488 ms** (1.22x) | **6.4 ms** (92x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5641 ms | 4689 ms | 5641 ms | Gradle `--build-cache`: 4284 ms | — | **8.2 ms** (685x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1384 ms | 212 ms | 1359 ms | `ccache`: 606 ms · `sccache`: 979 ms | **230 ms** (5.9x) | **5.4 ms** (252x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 405 ms | 185 ms | 402 ms | `sccache`: 570 ms | **295 ms** (1.36x) | **5.7 ms** (70x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5133 ms | 5352 ms | 5133 ms | Gradle `--build-cache`: 4850 ms | — | **8.5 ms** (601x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **143**.
