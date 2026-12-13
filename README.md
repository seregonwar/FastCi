# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a8787e5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,470** (26x) | **23,231** (19x) | **1,314** (1.8x) MB/s | 469 MB/s | 68.8 -> **8.2 us** (8.4x) | 59.1 -> **5.7 ms** (**10x**) | 1x | 19.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,286** (24x) | **7,799** (7.8x) | **736** (1.26x) MB/s | 316 MB/s | 95.8 -> **16.1 us** (5.9x) | 136.5 -> **11.3 ms** (**12x**) | 1x | 49.3 MiB |
| **Linux x64 (GCC)** | ASM | **8,001** (21x) | **38,173** (14x) | **1,274** (2.1x) MB/s | 1,881 MB/s | 46.9 -> **9.4 us** (5.0x) | 19.1 -> **2.7 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,848** (48x) | **12,600** (4.0x) | **879** (1.25x) MB/s | 2,311 MB/s | 52.1 -> **8.1 us** (6.4x) | 14.3 -> **1.8 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,308** (23x) | **16,173** (5.9x) | **843** (1.32x) MB/s | 581 MB/s | 87.8 -> **24.6 us** (3.6x) | 51.4 -> **7.8 ms** (**6.6x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,932** (21x) | **19,704** (13x) | **1,211** (2.0x) MB/s | 449 MB/s | 111.1 -> **36.7 us** (3.0x) | 479.9 -> **42.3 ms** (**11x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.1ms -> 7.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,932 MB/s**, SSE2 `find_byte` **19,704 MB/s**, statcache **111.1 -> 36.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **479.9 ms** to **42.3 ms** (**11.3x faster**, saving **875.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 579 ms | 99 ms | 345 ms | `ccache`: 103 ms · `sccache`: 113 ms | **119 ms** (2.9x) | **2.4 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 52 ms | 147 ms | `sccache`: 125 ms | **53 ms** (2.8x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3740 ms | 4044 ms | 3740 ms | Gradle `--build-cache`: 3471 ms | — | **2.3 ms** (1633x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 371 ms | 137 ms | 368 ms | `ccache`: 134 ms · `sccache`: 149 ms | **165 ms** (2.2x) | **4.4 ms** (84x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 231 ms | 104 ms | 226 ms | `sccache`: 202 ms | **77 ms** (2.9x) | **4.4 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5043 ms | 4843 ms | 5043 ms | Gradle `--build-cache`: 4518 ms | — | **3.7 ms** (1356x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 546 ms | 156 ms | 543 ms | `ccache`: 160 ms · `sccache`: 182 ms | **150 ms** (3.6x) | **1.4 ms** (385x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 195 ms | 76 ms | 197 ms | `sccache`: 186 ms | **53 ms** (3.7x) | **2.3 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5243 ms | 5609 ms | 5243 ms | Gradle `--build-cache`: 4770 ms | — | **1.6 ms** (3216x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 137 ms | 375 ms | `ccache`: 134 ms · `sccache`: 149 ms | **128 ms** (2.9x) | **1.1 ms** (326x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 227 ms | 103 ms | 235 ms | `sccache`: 197 ms | **50 ms** (4.7x) | **1.7 ms** (137x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4601 ms | 4616 ms | 4601 ms | Gradle `--build-cache`: 4306 ms | — | **1.2 ms** (3933x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 818 ms | 207 ms | 826 ms | `ccache`: 376 ms · `sccache`: 303 ms | **292 ms** (2.8x) | **3.8 ms** (219x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 1022 ms | 400 ms | 732 ms | `sccache`: 470 ms | **168 ms** (4.4x) | **5.3 ms** (139x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 8305 ms | 6730 ms | 8305 ms | Gradle `--build-cache`: 4267 ms | — | **4.1 ms** (2030x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2282 ms | 280 ms | 2317 ms | `ccache`: 418 ms · `sccache`: 1022 ms | **375 ms** (6.2x) | **9.4 ms** (247x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 516 ms | 232 ms | 509 ms | `sccache`: 672 ms | **234 ms** (2.2x) | **9.3 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8181 ms | 7988 ms | 8181 ms | Gradle `--build-cache`: 7286 ms | — | **16.4 ms** (498x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **162**.
