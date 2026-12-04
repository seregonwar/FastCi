# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ec5a528`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,061** (21x) | **31,055** (16x) | **1,278** (2.9x) MB/s | 632 MB/s | 109.7 -> **12.7 us** (8.6x) | 79.8 -> **6.9 ms** (**12x**) | 1x | 25.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,456** (24x) | **8,008** (8.1x) | **738** (1.23x) MB/s | 325 MB/s | 182.5 -> **10.6 us** (17x) | 138.8 -> **11.7 ms** (**12x**) | 1x | 52.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,351** (21x) | **41,060** (14x) | **1,136** (2.0x) MB/s | 2,030 MB/s | 41.0 -> **4.5 us** (9.1x) | 19.9 -> **2.1 ms** (**9.3x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,559** (47x) | **12,560** (4.3x) | **876** (1.24x) MB/s | 2,534 MB/s | 47.4 -> **3.9 us** (12x) | 14.2 -> **1.9 ms** (**7.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,371** (21x) | **16,393** (5.9x) | **1,177** (1.6x) MB/s | 1,330 MB/s | 54.8 -> **10.0 us** (5.5x) | 36.1 -> **6.2 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,030** (21x) | **39,683** (28x) | **1,228** (2.1x) MB/s | 481 MB/s | 116.6 -> **32.6 us** (3.6x) | 432.0 -> **42.2 ms** (**10x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.9x -> 20.7x
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 27.3x -> 21.3x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 22.3ms -> 42.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,030 MB/s**, SSE2 `find_byte` **39,683 MB/s**, statcache **116.6 -> 32.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **432.0 ms** to **42.2 ms** (**10.2x faster**, saving **779.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 631 ms | 152 ms | 464 ms | `ccache`: 146 ms · `sccache`: 330 ms | **168 ms** (2.8x) | **2.8 ms** (168x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 184 ms | 69 ms | 220 ms | `sccache`: 181 ms | **128 ms** (1.7x) | **3.9 ms** (57x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4307 ms | 4030 ms | 4307 ms | Gradle `--build-cache`: 3804 ms | — | **2.9 ms** (1465x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 571 ms | 133 ms | 357 ms | `ccache`: 129 ms · `sccache`: 147 ms | **168 ms** (2.1x) | **3.8 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 219 ms | 100 ms | 218 ms | `sccache`: 193 ms | **150 ms** (1.46x) | **5.4 ms** (40x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4749 ms | 4679 ms | 4749 ms | Gradle `--build-cache`: 4307 ms | — | **5.2 ms** (919x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 507 ms | 145 ms | 511 ms | `ccache`: 144 ms · `sccache`: 161 ms | **132 ms** (3.9x) | **1.1 ms** (464x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 203 ms | 71 ms | 217 ms | `sccache`: 191 ms | **109 ms** (2.0x) | **2.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5322 ms | 5307 ms | 5322 ms | Gradle `--build-cache`: 4918 ms | — | **1.2 ms** (4548x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 874 ms | 131 ms | 350 ms | `ccache`: 124 ms · `sccache`: 140 ms | **122 ms** (2.9x) | **1.0 ms** (336x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 209 ms | 97 ms | 208 ms | `sccache`: 181 ms | **121 ms** (1.7x) | **1.7 ms** (120x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4557 ms | 4525 ms | 4557 ms | Gradle `--build-cache`: 4089 ms | — | **1.1 ms** (3963x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 909 ms | 185 ms | 699 ms | `ccache`: 316 ms · `sccache`: 233 ms | **295 ms** (2.4x) | **2.0 ms** (344x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 485 ms | 171 ms | 429 ms | `sccache`: 470 ms | **320 ms** (1.34x) | **3.0 ms** (143x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3937 ms | 4371 ms | 3937 ms | Gradle `--build-cache`: 5153 ms | — | **3.6 ms** (1097x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2259 ms | 274 ms | 2473 ms | `ccache`: 397 ms · `sccache`: 1486 ms | **318 ms** (7.8x) | **9.1 ms** (273x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 582 ms | 250 ms | 565 ms | `sccache`: 1276 ms | **753 ms** (0.75x) | **11.3 ms** (50x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8045 ms | 7957 ms | 8045 ms | Gradle `--build-cache`: 7288 ms | — | **15.6 ms** (514x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **130**.
