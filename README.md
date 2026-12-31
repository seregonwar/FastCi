# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`247bff8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,003** (21x) | **16,063** (16x) | **1,043** (1.8x) MB/s | 346 MB/s | 102.5 -> **17.1 us** (6.0x) | 85.8 -> **8.1 ms** (**11x**) | 1x | 18.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,342** (24x) | **8,063** (8.0x) | **736** (1.25x) MB/s | 309 MB/s | 102.4 -> **16.9 us** (6.1x) | 143.7 -> **11.3 ms** (**13x**) | 1x | 53.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,983** (21x) | **67,234** (17x) | **1,559** (2.0x) MB/s | 2,638 MB/s | 32.4 -> **4.6 us** (7.0x) | 20.9 -> **1.5 ms** (**14x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,806** (48x) | **12,610** (4.0x) | **875** (1.24x) MB/s | 2,348 MB/s | 51.3 -> **8.1 us** (6.3x) | 17.8 -> **2.1 ms** (**8.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,231** (22x) | **15,873** (6.1x) | **996** (1.8x) MB/s | 1,173 MB/s | 160.5 -> **16.0 us** (10x) | 47.4 -> **6.7 ms** (**7.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,128** (22x) | **28,551** (30x) | **1,220** (2.1x) MB/s | 419 MB/s | 107.0 -> **35.2 us** (3.0x) | 459.6 -> **39.9 ms** (**12x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 20.9ms -> 39.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,128 MB/s**, SSE2 `find_byte` **28,551 MB/s**, statcache **107.0 -> 35.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **459.6 ms** to **39.9 ms** (**11.5x faster**, saving **839.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 562 ms | 155 ms | 542 ms | `ccache`: 159 ms · `sccache`: 181 ms | **191 ms** (2.8x) | **3.2 ms** (168x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 192 ms | 73 ms | 199 ms | `sccache`: 177 ms | **74 ms** (2.7x) | **4.2 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5681 ms | 5287 ms | 5681 ms | Gradle `--build-cache`: 4800 ms | — | **3.6 ms** (1556x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 390 ms | 142 ms | 1165 ms | `ccache`: 136 ms · `sccache`: 157 ms | **175 ms** (6.7x) | **4.0 ms** (294x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 108 ms | 241 ms | `sccache`: 215 ms | **79 ms** (3.1x) | **4.6 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5220 ms | 5216 ms | 5220 ms | Gradle `--build-cache`: 4817 ms | — | **3.7 ms** (1407x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 362 ms | 114 ms | 382 ms | `ccache`: 118 ms · `sccache`: 126 ms | **105 ms** (3.6x) | **0.9 ms** (425x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 154 ms | 55 ms | 152 ms | `sccache`: 144 ms | **40 ms** (3.8x) | **1.7 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3956 ms | 4009 ms | 3956 ms | Gradle `--build-cache`: 3677 ms | — | **0.9 ms** (4600x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 365 ms | 142 ms | 382 ms | `ccache`: 135 ms · `sccache`: 155 ms | **126 ms** (3.0x) | **1.3 ms** (303x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 106 ms | 236 ms | `sccache`: 209 ms | **48 ms** (4.9x) | **1.7 ms** (139x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5315 ms | 5062 ms | 5315 ms | Gradle `--build-cache`: 4658 ms | — | **1.2 ms** (4357x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 898 ms | 190 ms | 864 ms | `ccache`: 386 ms · `sccache`: 315 ms | **265 ms** (3.3x) | **2.1 ms** (413x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 713 ms | 246 ms | 618 ms | `sccache`: 599 ms | **254 ms** (2.4x) | **3.0 ms** (207x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6339 ms | 5275 ms | 6339 ms | Gradle `--build-cache`: 5532 ms | — | **3.4 ms** (1853x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2356 ms | 339 ms | 2364 ms | `ccache`: 401 ms · `sccache`: 1030 ms | **328 ms** (7.2x) | **8.9 ms** (264x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 552 ms | 245 ms | 528 ms | `sccache`: 825 ms | **252 ms** (2.1x) | **9.2 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8246 ms | 7991 ms | 8246 ms | Gradle `--build-cache`: 7670 ms | — | **15.8 ms** (524x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **184**.
