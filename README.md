# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8cf0732`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,454** (26x) | **22,578** (19x) | **1,300** (1.9x) MB/s | 473 MB/s | 93.6 -> **11.5 us** (8.1x) | 75.1 -> **6.0 ms** (**12x**) | 1x | 22.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,117** (24x) | **8,016** (7.9x) | **735** (1.22x) MB/s | 299 MB/s | 188.8 -> **14.5 us** (13x) | 188.2 -> **14.5 ms** (**13x**) | 1x | 59.2 MiB |
| **Linux x64 (GCC)** | ASM | **11,254** (21x) | **68,316** (16x) | **1,538** (3.2x) MB/s | 2,762 MB/s | 40.1 -> **7.8 us** (5.1x) | 18.1 -> **1.8 ms** (**9.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,248** (47x) | **12,649** (4.1x) | **872** (1.23x) MB/s | 2,206 MB/s | 49.5 -> **6.2 us** (8.0x) | 21.9 -> **2.2 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,952** (22x) | **14,688** (12x) | **1,160** (2.1x) MB/s | 902 MB/s | 59.9 -> **20.7 us** (2.9x) | 68.6 -> **8.5 ms** (**8.1x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,050** (21x) | **30,944** (11x) | **1,126** (2.0x) MB/s | 456 MB/s | 111.4 -> **41.8 us** (2.7x) | 383.6 -> **38.2 ms** (**10x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.6ms -> 8.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,050 MB/s**, SSE2 `find_byte` **30,944 MB/s**, statcache **111.4 -> 41.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **383.6 ms** to **38.2 ms** (**10.0x faster**, saving **690.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 697 ms | 110 ms | 357 ms | `ccache`: 109 ms · `sccache`: 117 ms | **238 ms** (1.5x) | **2.2 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 52 ms | 143 ms | `sccache`: 126 ms | **86 ms** (1.7x) | **3.5 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3875 ms | 3607 ms | 3875 ms | Gradle `--build-cache`: 3397 ms | — | **2.2 ms** (1770x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 785 ms | 154 ms | 436 ms | `ccache`: 159 ms · `sccache`: 169 ms | **333 ms** (1.31x) | **4.6 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 273 ms | 129 ms | 276 ms | `sccache`: 245 ms | **153 ms** (1.8x) | **5.0 ms** (55x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5617 ms | 5544 ms | 5617 ms | Gradle `--build-cache`: 5054 ms | — | **4.8 ms** (1170x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 333 ms | 114 ms | 332 ms | `ccache`: 116 ms · `sccache`: 128 ms | **125 ms** (2.7x) | **1.1 ms** (307x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 71 ms | 148 ms | `sccache`: 139 ms | **73 ms** (2.0x) | **1.7 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3207 ms | 3121 ms | 3207 ms | Gradle `--build-cache`: 3028 ms | — | **1.3 ms** (2505x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 140 ms | 379 ms | `ccache`: 137 ms · `sccache`: 153 ms | **139 ms** (2.7x) | **1.1 ms** (339x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 183 ms | 231 ms | `sccache`: 201 ms | **94 ms** (2.4x) | **1.8 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5141 ms | 5006 ms | 5141 ms | Gradle `--build-cache`: 4693 ms | — | **1.2 ms** (4249x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 794 ms | 179 ms | 796 ms | `ccache`: 361 ms · `sccache`: 295 ms | **321 ms** (2.5x) | **4.0 ms** (197x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 641 ms | 198 ms | 491 ms | `sccache`: 554 ms | **353 ms** (1.39x) | **2.7 ms** (185x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8707 ms | 7093 ms | 8707 ms | Gradle `--build-cache`: 5956 ms | — | **8.3 ms** (1044x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2083 ms | 272 ms | 2071 ms | `ccache`: 368 ms · `sccache`: 1403 ms | **450 ms** (4.6x) | **9.7 ms** (215x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 584 ms | 265 ms | 587 ms | `sccache`: 858 ms | **364 ms** (1.6x) | **8.4 ms** (70x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7920 ms | 7530 ms | 7920 ms | Gradle `--build-cache`: 7015 ms | — | **13.6 ms** (583x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **107**.
