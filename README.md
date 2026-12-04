# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`13da686`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,591** (26x) | **23,231** (19x) | **1,299** (1.8x) MB/s | 508 MB/s | 67.2 -> **8.4 us** (8.0x) | 52.8 -> **5.7 ms** (**9.3x**) | 1x | 25.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **13,625** (36x) | **12,145** (8.2x) | **939** (1.18x) MB/s | 455 MB/s | 73.7 -> **10.0 us** (7.4x) | 91.4 -> **7.5 ms** (**12x**) | 1x | 54.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,453** (21x) | **63,010** (17x) | **1,481** (2.0x) MB/s | 2,654 MB/s | 33.8 -> **4.8 us** (7.0x) | 10.5 -> **1.3 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,943** (48x) | **12,608** (4.0x) | **877** (1.25x) MB/s | 2,430 MB/s | 52.2 -> **8.3 us** (6.3x) | 16.6 -> **1.9 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **3,862** (15x) | **7,290** (5.8x) | **841** (1.40x) MB/s | 779 MB/s | 72.3 -> **14.9 us** (4.9x) | 58.0 -> **9.2 ms** (**6.3x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,042** (21x) | **34,149** (23x) | **1,224** (2.4x) MB/s | 482 MB/s | 110.6 -> **35.0 us** (3.2x) | 491.7 -> **37.7 ms** (**13x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 21.1x -> 14.6x
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.6ms -> 9.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,042 MB/s**, SSE2 `find_byte` **34,149 MB/s**, statcache **110.6 -> 35.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **491.7 ms** to **37.7 ms** (**13.1x faster**, saving **908.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 748 ms | 97 ms | 341 ms | `ccache`: 100 ms · `sccache`: 113 ms | **117 ms** (2.9x) | **2.2 ms** (158x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 141 ms | 49 ms | 135 ms | `sccache`: 114 ms | **95 ms** (1.42x) | **3.4 ms** (39x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3652 ms | 3905 ms | 3652 ms | Gradle `--build-cache`: 3323 ms | — | **2.2 ms** (1668x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 292 ms | 80 ms | 236 ms | `ccache`: 75 ms · `sccache`: 90 ms | **99 ms** (2.4x) | **2.5 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 143 ms | 66 ms | 144 ms | `sccache`: 127 ms | **107 ms** (1.35x) | **3.1 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2532 ms | 2476 ms | 2532 ms | Gradle `--build-cache`: 2307 ms | — | **2.6 ms** (963x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 355 ms | 98 ms | 347 ms | `ccache`: 97 ms · `sccache`: 114 ms | **94 ms** (3.7x) | **0.8 ms** (408x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 149 ms | 53 ms | 147 ms | `sccache`: 129 ms | **78 ms** (1.9x) | **1.6 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3810 ms | 3967 ms | 3810 ms | Gradle `--build-cache`: 3577 ms | — | **0.8 ms** (4704x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 498 ms | 131 ms | 358 ms | `ccache`: 125 ms · `sccache`: 145 ms | **122 ms** (2.9x) | **1.2 ms** (303x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 218 ms | 103 ms | 220 ms | `sccache`: 189 ms | **127 ms** (1.7x) | **1.7 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4525 ms | 4441 ms | 4525 ms | Gradle `--build-cache`: 4225 ms | — | **1.1 ms** (3935x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 920 ms | 213 ms | 912 ms | `ccache`: 346 ms · `sccache`: 301 ms | **257 ms** (3.5x) | **3.0 ms** (305x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 505 ms | 210 ms | 442 ms | `sccache`: 628 ms | **324 ms** (1.36x) | **3.7 ms** (119x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9284 ms | 5928 ms | 9284 ms | Gradle `--build-cache`: 4937 ms | — | **2.8 ms** (3339x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2251 ms | 282 ms | 2241 ms | `ccache`: 558 ms · `sccache`: 1489 ms | **339 ms** (6.6x) | **9.2 ms** (245x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 531 ms | 240 ms | 524 ms | `sccache`: 749 ms | **382 ms** (1.37x) | **9.1 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8192 ms | 8029 ms | 8192 ms | Gradle `--build-cache`: 7557 ms | — | **15.7 ms** (521x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **149**.
