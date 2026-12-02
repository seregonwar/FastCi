# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9c13ec8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **11,089** (21x) | **34,183** (16x) | **1,398** (2.9x) MB/s | 724 MB/s | 94.6 -> **16.2 us** (5.8x) | 74.7 -> **6.5 ms** (**11x**) | 1x | 24.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,498** (24x) | **7,553** (7.8x) | **736** (1.27x) MB/s | 315 MB/s | 165.4 -> **15.1 us** (11x) | 145.0 -> **13.5 ms** (**11x**) | 1x | 59.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,590** (21x) | **64,221** (18x) | **1,483** (2.0x) MB/s | 2,870 MB/s | 32.3 -> **4.1 us** (7.8x) | 10.5 -> **1.4 ms** (**7.6x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,319** (47x) | **12,442** (4.3x) | **876** (1.24x) MB/s | 2,150 MB/s | 51.9 -> **6.2 us** (8.3x) | 19.6 -> **2.3 ms** (**8.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,940** (23x) | **14,035** (5.5x) | **642** (1.05x) MB/s | 460 MB/s | 172.2 -> **44.5 us** (3.9x) | 52.0 -> **8.4 ms** (**6.2x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,634** (18x) | **43,353** (26x) | **1,117** (1.9x) MB/s | 476 MB/s | 95.3 -> **30.8 us** (3.1x) | 357.4 -> **33.2 ms** (**11x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.1ms -> 8.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,634 MB/s**, SSE2 `find_byte` **43,353 MB/s**, statcache **95.3 -> 30.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **357.4 ms** to **33.2 ms** (**10.8x faster**, saving **648.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 349 ms | 118 ms | 398 ms | `ccache`: 122 ms · `sccache`: 136 ms | **242 ms** (1.6x) | **2.3 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 157 ms | 60 ms | 155 ms | `sccache`: 151 ms | **171 ms** (0.91x) | **3.3 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3410 ms | 3360 ms | 3410 ms | Gradle `--build-cache`: 3034 ms | — | **2.5 ms** (1381x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 561 ms | 140 ms | 376 ms | `ccache`: 135 ms · `sccache`: 154 ms | **296 ms** (1.27x) | **4.0 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 227 ms | 104 ms | 235 ms | `sccache`: 205 ms | **156 ms** (1.50x) | **4.8 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4922 ms | 4779 ms | 4922 ms | Gradle `--build-cache`: 4470 ms | — | **4.5 ms** (1091x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 340 ms | 96 ms | 341 ms | `ccache`: 141 ms · `sccache`: 115 ms | **108 ms** (3.2x) | **0.8 ms** (443x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 138 ms | 47 ms | 128 ms | `sccache`: 109 ms | **69 ms** (1.8x) | **1.6 ms** (80x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4035 ms | 3590 ms | 4035 ms | Gradle `--build-cache`: 3369 ms | — | **0.8 ms** (4861x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 393 ms | 148 ms | 388 ms | `ccache`: 143 ms · `sccache`: 160 ms | **150 ms** (2.6x) | **1.2 ms** (315x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 252 ms | 111 ms | 249 ms | `sccache`: 230 ms | **149 ms** (1.7x) | **2.0 ms** (124x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5579 ms | 5356 ms | 5579 ms | Gradle `--build-cache`: 4962 ms | — | **1.4 ms** (4133x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 999 ms | 244 ms | 1005 ms | `ccache`: 426 ms · `sccache`: 380 ms | **424 ms** (2.4x) | **3.9 ms** (261x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 625 ms | 223 ms | 648 ms | `sccache`: 739 ms | **478 ms** (1.36x) | **12.4 ms** (52x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8967 ms | 7535 ms | 8967 ms | Gradle `--build-cache`: 6652 ms | — | **6.7 ms** (1344x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1986 ms | 257 ms | 1990 ms | `ccache`: 345 ms · `sccache`: 1334 ms | **440 ms** (4.5x) | **9.5 ms** (210x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 513 ms | 233 ms | 510 ms | `sccache`: 725 ms | **375 ms** (1.36x) | **7.0 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7848 ms | 7492 ms | 7848 ms | Gradle `--build-cache`: 7063 ms | — | **11.4 ms** (690x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **111**.
