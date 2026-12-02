# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`f0d4243`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,958** (21x) | **18,395** (16x) | **1,334** (1.8x) MB/s | 443 MB/s | 128.0 -> **19.8 us** (6.5x) | 88.8 -> **8.2 ms** (**11x**) | 1x | 21.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,409** (24x) | **7,909** (7.9x) | **738** (1.22x) MB/s | 307 MB/s | 167.7 -> **13.9 us** (12x) | 138.3 -> **12.6 ms** (**11x**) | 1x | 57.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,459** (21x) | **64,162** (17x) | **1,483** (2.0x) MB/s | 2,729 MB/s | 32.8 -> **4.4 us** (7.4x) | 16.5 -> **1.4 ms** (**12x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,265** (47x) | **12,598** (4.0x) | **877** (1.25x) MB/s | 2,320 MB/s | 50.0 -> **6.2 us** (8.1x) | 27.5 -> **2.0 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,648** (24x) | **11,040** (4.2x) | **1,239** (1.7x) MB/s | 469 MB/s | 56.5 -> **13.5 us** (4.2x) | 24.5 -> **4.4 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,046** (22x) | **37,535** (16x) | **1,157** (1.9x) MB/s | 483 MB/s | 132.3 -> **52.6 us** (2.5x) | 367.7 -> **47.6 ms** (**7.7x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 32.0x -> 24.2x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.6ms -> 47.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,046 MB/s**, SSE2 `find_byte` **37,535 MB/s**, statcache **132.3 -> 52.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **367.7 ms** to **47.6 ms** (**7.7x faster**, saving **640.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 664 ms | 145 ms | 434 ms | `ccache`: 146 ms | **322 ms** (1.35x) | **2.9 ms** (151x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 176 ms | 66 ms | 177 ms | `sccache`: n/a | **103 ms** (1.7x) | **3.9 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4236 ms | 4122 ms | 4236 ms | Gradle `--build-cache`: 3965 ms | — | **2.9 ms** (1476x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 558 ms | 135 ms | 359 ms | `ccache`: 135 ms | **288 ms** (1.24x) | **4.0 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 216 ms | 96 ms | 222 ms | `sccache`: n/a | **103 ms** (2.1x) | **4.8 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4627 ms | 4552 ms | 4627 ms | Gradle `--build-cache`: 4309 ms | — | **3.8 ms** (1211x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 352 ms | 106 ms | 352 ms | `ccache`: 111 ms | **115 ms** (3.1x) | **0.8 ms** (457x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 154 ms | 56 ms | 156 ms | `sccache`: 139 ms | **77 ms** (2.0x) | **1.7 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4253 ms | 3828 ms | 4253 ms | Gradle `--build-cache`: 3579 ms | — | **0.9 ms** (4726x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 383 ms | 201 ms | 388 ms | `ccache`: 142 ms | **146 ms** (2.7x) | **1.1 ms** (337x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 105 ms | 235 ms | `sccache`: 211 ms | **104 ms** (2.3x) | **1.8 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5028 ms | 5024 ms | 5028 ms | Gradle `--build-cache`: 4574 ms | — | **1.2 ms** (4298x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 574 ms | 152 ms | 549 ms | `ccache`: 224 ms | **244 ms** (2.3x) | **1.7 ms** (317x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 369 ms | 140 ms | 356 ms | `sccache`: 392 ms | **298 ms** (1.20x) | **2.6 ms** (137x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3400 ms | 3194 ms | 3400 ms | Gradle `--build-cache`: 2865 ms | — | **2.6 ms** (1293x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2304 ms | 314 ms | 2338 ms | `ccache`: 434 ms | **2479 ms** (0.94x) | **11.1 ms** (211x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 528 ms | 245 ms | 511 ms | `sccache`: n/a | **333 ms** (1.5x) | **9.7 ms** (53x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8545 ms | 8168 ms | 8545 ms | Gradle `--build-cache`: 7853 ms | — | **19.0 ms** (450x) |

Total archived runs in [`history.json`](history.json): **70**.
