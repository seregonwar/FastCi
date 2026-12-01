# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8105ad8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **6,895** (20x) | **15,549** (17x) | **1,022** (1.8x) MB/s | 352 MB/s | 142.3 -> **2.5 us** (56x) | 110.0 -> **9.3 ms** (**12x**) | 1x | 23.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,283** (24x) | **7,859** (8.0x) | **736** (1.18x) MB/s | 328 MB/s | 156.8 -> **1.2 us** (127x) | 157.5 -> **12.2 ms** (**13x**) | 1x | 58.1 MiB |
| **Linux x64 (GCC)** | ASM | **8,903** (20x) | **45,276** (13x) | **1,540** (2.1x) MB/s | 2,255 MB/s | 34.0 -> **1.3 us** (27x) | 22.9 -> **2.2 ms** (**10x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,345** (44x) | **12,605** (4.3x) | **874** (1.24x) MB/s | 2,163 MB/s | 45.0 -> **0.8 us** (59x) | 27.7 -> **2.1 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,723** (28x) | **14,652** (5.9x) | **1,118** (1.7x) MB/s | 526 MB/s | 108.0 -> **2.7 us** (40x) | 34.1 -> **5.0 ms** (**6.8x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,687** (20x) | **34,874** (11x) | **1,201** (1.8x) MB/s | 485 MB/s | 71.7 -> **4.0 us** (18x) | 535.8 -> **34.9 ms** (**15x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 21.5ms -> 34.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,687 MB/s**, SSE2 `find_byte` **34,874 MB/s**, statcache **71.7 -> 4.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **535.8 ms** to **34.9 ms** (**15.3x faster**, saving **1001.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 564 ms | 178 ms | 566 ms | `ccache`: 184 ms | **367 ms** (1.5x) | **3.4 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 221 ms | 84 ms | 221 ms | `sccache`: n/a | **84 ms** (2.6x) | **4.7 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5810 ms | 5584 ms | 5810 ms | Gradle `--build-cache`: 4991 ms | — | **3.8 ms** (1549x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 375 ms | 137 ms | 387 ms | `ccache`: 132 ms | **250 ms** (1.5x) | **3.7 ms** (105x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 228 ms | 101 ms | 226 ms | `sccache`: n/a | **80 ms** (2.8x) | **4.7 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4831 ms | 4639 ms | 4831 ms | Gradle `--build-cache`: 4418 ms | — | **4.6 ms** (1053x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 483 ms | 149 ms | 516 ms | `ccache`: 150 ms | **162 ms** (3.2x) | **1.0 ms** (506x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 179 ms | 69 ms | 187 ms | `sccache`: 176 ms | **54 ms** (3.5x) | **2.0 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4620 ms | 4877 ms | 4620 ms | Gradle `--build-cache`: 4041 ms | — | **1.3 ms** (3500x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 414 ms | 154 ms | 392 ms | `ccache`: 156 ms | **149 ms** (2.6x) | **1.1 ms** (350x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 257 ms | 113 ms | 250 ms | `sccache`: 228 ms | **58 ms** (4.3x) | **2.1 ms** (118x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5628 ms | 5443 ms | 5628 ms | Gradle `--build-cache`: 5316 ms | — | **1.2 ms** (4502x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 670 ms | 178 ms | 760 ms | `ccache`: 256 ms | **263 ms** (2.9x) | **1.8 ms** (427x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 478 ms | 168 ms | 420 ms | `sccache`: 509 ms | **196 ms** (2.1x) | **4.0 ms** (106x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4886 ms | 4880 ms | 4886 ms | Gradle `--build-cache`: 3628 ms | — | **3.0 ms** (1618x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2154 ms | 298 ms | 2142 ms | `ccache`: 444 ms | **2244 ms** (0.95x) | **6.8 ms** (316x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 507 ms | 234 ms | 498 ms | `sccache`: n/a | **199 ms** (2.5x) | **7.2 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7785 ms | 7628 ms | 7785 ms | Gradle `--build-cache`: 7149 ms | — | **11.8 ms** (660x) |

Total archived runs in [`history.json`](history.json): **38**.
