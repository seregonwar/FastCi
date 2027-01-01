# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ae51092`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,815** (21x) | **28,239** (15x) | **1,223** (2.9x) MB/s | 612 MB/s | 77.5 -> **14.3 us** (5.4x) | 78.4 -> **6.9 ms** (**11x**) | 1x | 21.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,292** (24x) | **8,083** (8.3x) | **733** (1.26x) MB/s | 306 MB/s | 102.1 -> **18.4 us** (5.5x) | 151.2 -> **11.7 ms** (**13x**) | 1x | 56.2 MiB |
| **Linux x64 (GCC)** | ASM | **7,775** (21x) | **44,704** (15x) | **1,190** (2.0x) MB/s | 2,126 MB/s | 41.0 -> **6.0 us** (6.8x) | 16.9 -> **2.0 ms** (**8.5x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,774** (48x) | **12,478** (4.0x) | **880** (1.25x) MB/s | 2,338 MB/s | 51.7 -> **8.1 us** (6.3x) | 16.3 -> **2.1 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,673** (18x) | **15,936** (14x) | **642** (0.89x) MB/s | 979 MB/s | 76.1 -> **16.9 us** (4.5x) | 49.4 -> **10.7 ms** (**4.6x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,813** (18x) | **51,216** (16x) | **1,253** (1.9x) MB/s | 553 MB/s | 71.0 -> **18.6 us** (3.8x) | 387.4 -> **38.6 ms** (**10x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 25.1x -> 18.1x
- macOS ARM64 (Clang): 12-job warm DAG shifted 7.5ms -> 10.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,813 MB/s**, SSE2 `find_byte` **51,216 MB/s**, statcache **71.0 -> 18.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **387.4 ms** to **38.6 ms** (**10.0x faster**, saving **697.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 421 ms | 143 ms | 420 ms | `ccache`: 148 ms · `sccache`: 169 ms | **169 ms** (2.5x) | **3.9 ms** (108x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 215 ms | 75 ms | 215 ms | `sccache`: 168 ms | **67 ms** (3.2x) | **4.3 ms** (50x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3758 ms | 3760 ms | 3758 ms | Gradle `--build-cache`: 3280 ms | — | **3.2 ms** (1189x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 401 ms | 143 ms | 386 ms | `ccache`: 136 ms · `sccache`: 157 ms | **171 ms** (2.3x) | **6.2 ms** (62x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 110 ms | 243 ms | `sccache`: 215 ms | **84 ms** (2.9x) | **5.6 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5200 ms | 5070 ms | 5200 ms | Gradle `--build-cache`: 4821 ms | — | **5.2 ms** (1000x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 461 ms | 129 ms | 462 ms | `ccache`: 131 ms · `sccache`: 144 ms | **104 ms** (4.4x) | **1.1 ms** (409x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 185 ms | 68 ms | 185 ms | `sccache`: 164 ms | **50 ms** (3.7x) | **2.0 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5221 ms | 4982 ms | 5221 ms | Gradle `--build-cache`: 4734 ms | — | **1.2 ms** (4463x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 138 ms | 374 ms | `ccache`: 135 ms · `sccache`: 151 ms | **109 ms** (3.4x) | **1.2 ms** (317x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 103 ms | 231 ms | `sccache`: 205 ms | **49 ms** (4.7x) | **1.8 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5006 ms | 4796 ms | 5006 ms | Gradle `--build-cache`: 4500 ms | — | **1.2 ms** (4103x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1241 ms | 268 ms | 1347 ms | `ccache`: 449 ms · `sccache`: 408 ms | **234 ms** (5.8x) | **2.2 ms** (618x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 507 ms | 251 ms | 586 ms | `sccache`: 627 ms | **262 ms** (2.2x) | **4.7 ms** (124x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9455 ms | 7670 ms | 9455 ms | Gradle `--build-cache`: 5977 ms | — | **3.0 ms** (3141x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1440 ms | 204 ms | 1459 ms | `ccache`: 263 ms · `sccache`: 688 ms | **217 ms** (6.7x) | **3.4 ms** (433x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 402 ms | 180 ms | 398 ms | `sccache`: 493 ms | **153 ms** (2.6x) | **3.2 ms** (125x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6810 ms | 7733 ms | 6810 ms | Gradle `--build-cache`: 6262 ms | — | **4.0 ms** (1711x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **227**.
