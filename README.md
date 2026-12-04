# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`f654923`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,570** (26x) | **23,109** (19x) | **1,311** (1.8x) MB/s | 516 MB/s | 66.6 -> **7.9 us** (8.4x) | 54.2 -> **4.7 ms** (**12x**) | 1x | 17.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,374** (24x) | **8,030** (8.2x) | **736** (1.22x) MB/s | 310 MB/s | 92.8 -> **14.0 us** (6.6x) | 126.0 -> **10.9 ms** (**12x**) | 1x | 47.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,492** (21x) | **60,943** (17x) | **1,482** (2.1x) MB/s | 2,630 MB/s | 33.2 -> **4.7 us** (7.1x) | 11.8 -> **1.4 ms** (**8.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,201** (44x) | **12,389** (4.0x) | **871** (1.23x) MB/s | 2,390 MB/s | 52.2 -> **8.5 us** (6.1x) | 21.7 -> **2.1 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,137** (21x) | **5,247** (3.0x) | **553** (1.39x) MB/s | 405 MB/s | 65.4 -> **40.4 us** (1.6x) | 59.1 -> **7.4 ms** (**8.0x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,257** (21x) | **65,005** (16x) | **1,480** (3.1x) MB/s | 802 MB/s | 60.5 -> **16.1 us** (3.8x) | 354.5 -> **25.0 ms** (**14x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 38.6x -> 24.3x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 7.2ms -> 10.9ms
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 27.6x -> 21.5x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,257 MB/s**, SSE2 `find_byte` **65,005 MB/s**, statcache **60.5 -> 16.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **354.5 ms** to **25.0 ms** (**14.2x faster**, saving **658.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 680 ms | 95 ms | 338 ms | `ccache`: 99 ms · `sccache`: 113 ms | **118 ms** (2.9x) | **2.2 ms** (152x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 140 ms | 48 ms | 132 ms | `sccache`: 113 ms | **82 ms** (1.6x) | **3.4 ms** (39x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3865 ms | 4039 ms | 3865 ms | Gradle `--build-cache`: 3672 ms | — | **2.2 ms** (1741x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 358 ms | 133 ms | 352 ms | `ccache`: 129 ms · `sccache`: 142 ms | **158 ms** (2.2x) | **3.6 ms** (97x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 211 ms | 96 ms | 211 ms | `sccache`: 194 ms | **149 ms** (1.41x) | **4.3 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4792 ms | 4627 ms | 4792 ms | Gradle `--build-cache`: 4419 ms | — | **4.1 ms** (1180x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 118 ms | 360 ms | `ccache`: 109 ms · `sccache`: 121 ms | **101 ms** (3.6x) | **0.9 ms** (409x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 56 ms | 146 ms | `sccache`: 132 ms | **79 ms** (1.9x) | **1.6 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3964 ms | 3983 ms | 3964 ms | Gradle `--build-cache`: 3446 ms | — | **0.9 ms** (4505x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 415 ms | 145 ms | 386 ms | `ccache`: 141 ms · `sccache`: 162 ms | **132 ms** (2.9x) | **1.4 ms** (276x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 106 ms | 234 ms | `sccache`: 216 ms | **138 ms** (1.7x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5189 ms | 5241 ms | 5189 ms | Gradle `--build-cache`: 4693 ms | — | **1.3 ms** (3931x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1499 ms | 244 ms | 1220 ms | `ccache`: 410 ms · `sccache`: 451 ms | **381 ms** (3.2x) | **4.5 ms** (272x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 641 ms | 194 ms | 499 ms | `sccache`: 425 ms | **422 ms** (1.18x) | **4.2 ms** (119x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4782 ms | 4588 ms | 4782 ms | Gradle `--build-cache`: 3672 ms | — | **4.1 ms** (1172x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1248 ms | 177 ms | 1239 ms | `ccache`: 339 ms · `sccache`: 904 ms | **218 ms** (5.7x) | **5.0 ms** (247x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 349 ms | 155 ms | 364 ms | `sccache`: 523 ms | **277 ms** (1.32x) | **4.9 ms** (75x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4870 ms | 4681 ms | 4870 ms | Gradle `--build-cache`: 4383 ms | — | **7.9 ms** (620x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **151**.
