# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`f699a55`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,474** (26x) | **20,452** (17x) | **1,308** (1.9x) MB/s | 485 MB/s | 72.7 -> **7.9 us** (9.2x) | 60.8 -> **5.5 ms** (**11x**) | 1x | 18.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,357** (24x) | **7,568** (7.7x) | **736** (1.23x) MB/s | 314 MB/s | 100.9 -> **14.8 us** (6.8x) | 136.2 -> **10.3 ms** (**13x**) | 1x | 47.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,818** (20x) | **42,243** (16x) | **1,218** (2.1x) MB/s | 1,809 MB/s | 46.5 -> **9.4 us** (5.0x) | 20.1 -> **2.7 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,927** (48x) | **12,629** (4.0x) | **878** (1.24x) MB/s | 2,450 MB/s | 51.7 -> **8.2 us** (6.3x) | 15.0 -> **1.8 ms** (**8.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,707** (21x) | **17,118** (5.9x) | **1,229** (1.6x) MB/s | 1,513 MB/s | 49.4 -> **10.8 us** (4.6x) | 29.3 -> **4.7 ms** (**6.2x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,974** (21x) | **30,809** (24x) | **1,225** (2.1x) MB/s | 464 MB/s | 110.7 -> **35.5 us** (3.1x) | 425.9 -> **42.9 ms** (**9.9x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.9ms -> 42.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,974 MB/s**, SSE2 `find_byte` **30,809 MB/s**, statcache **110.7 -> 35.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **425.9 ms** to **42.9 ms** (**9.9x faster**, saving **766.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 714 ms | 104 ms | 358 ms | `ccache`: 105 ms · `sccache`: 120 ms | **129 ms** (2.8x) | **2.5 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 147 ms | 53 ms | 147 ms | `sccache`: 124 ms | **92 ms** (1.6x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4148 ms | 3863 ms | 4148 ms | Gradle `--build-cache`: 3681 ms | — | **2.3 ms** (1773x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 632 ms | 141 ms | 376 ms | `ccache`: 137 ms · `sccache`: 155 ms | **174 ms** (2.2x) | **4.5 ms** (83x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 246 ms | 108 ms | 242 ms | `sccache`: 219 ms | **170 ms** (1.42x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4957 ms | 4816 ms | 4957 ms | Gradle `--build-cache`: 4465 ms | — | **4.0 ms** (1230x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 554 ms | 159 ms | 548 ms | `ccache`: 159 ms · `sccache`: 179 ms | **152 ms** (3.6x) | **1.4 ms** (383x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 198 ms | 74 ms | 195 ms | `sccache`: 182 ms | **120 ms** (1.6x) | **2.3 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5751 ms | 5424 ms | 5751 ms | Gradle `--build-cache`: 5241 ms | — | **1.7 ms** (3423x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 362 ms | 131 ms | 360 ms | `ccache`: 128 ms · `sccache`: 145 ms | **122 ms** (2.9x) | **1.1 ms** (313x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 223 ms | 101 ms | 228 ms | `sccache`: 193 ms | **130 ms** (1.8x) | **1.6 ms** (138x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4697 ms | 4680 ms | 4697 ms | Gradle `--build-cache`: 4335 ms | — | **1.3 ms** (3728x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 553 ms | 127 ms | 539 ms | `ccache`: 215 ms · `sccache`: 590 ms | **219 ms** (2.5x) | **2.2 ms** (250x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 353 ms | 140 ms | 380 ms | `sccache`: 327 ms | **241 ms** (1.6x) | **2.6 ms** (146x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3221 ms | 3413 ms | 3221 ms | Gradle `--build-cache`: 2713 ms | — | **2.4 ms** (1353x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2286 ms | 281 ms | 2264 ms | `ccache`: 481 ms · `sccache`: 1512 ms | **351 ms** (6.4x) | **9.5 ms** (239x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 495 ms | 227 ms | 490 ms | `sccache`: 760 ms | **810 ms** (0.60x) | **9.9 ms** (50x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8343 ms | 7895 ms | 8343 ms | Gradle `--build-cache`: 7564 ms | — | **16.1 ms** (519x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **147**.
