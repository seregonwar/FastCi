# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ce40a31`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,831** (21x) | **16,138** (16x) | **1,049** (1.8x) MB/s | 321 MB/s | 173.4 -> **21.5 us** (8.1x) | 110.8 -> **11.3 ms** (**9.8x**) | 1x | 24.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,155** (24x) | **7,557** (7.5x) | **736** (1.18x) MB/s | 303 MB/s | 177.5 -> **16.8 us** (11x) | 152.8 -> **11.5 ms** (**13x**) | 1x | 40.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,614** (21x) | **64,209** (17x) | **1,472** (2.0x) MB/s | 2,795 MB/s | 33.0 -> **4.3 us** (7.7x) | 16.1 -> **1.4 ms** (**11x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,153** (48x) | **12,712** (4.1x) | **880** (1.24x) MB/s | 2,266 MB/s | 50.3 -> **6.2 us** (8.1x) | 23.0 -> **1.9 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,845** (25x) | **15,524** (7.1x) | **1,137** (1.7x) MB/s | 1,125 MB/s | 63.8 -> **15.3 us** (4.2x) | 47.3 -> **12.2 ms** (**3.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,042** (21x) | **32,680** (12x) | **1,210** (2.0x) MB/s | 481 MB/s | 132.6 -> **56.2 us** (2.4x) | 474.5 -> **38.9 ms** (**12x**) | 2x | 5.7 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.6x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.7ms -> 11.3ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.6ms -> 12.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,042 MB/s**, SSE2 `find_byte` **32,680 MB/s**, statcache **132.6 -> 56.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **474.5 ms** to **38.9 ms** (**12.2x faster**, saving **871.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 683 ms | 174 ms | 583 ms | `ccache`: 178 ms | **401 ms** (1.45x) | **3.4 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 209 ms | 79 ms | 211 ms | `sccache`: n/a | **127 ms** (1.7x) | **4.3 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5858 ms | 5564 ms | 5858 ms | Gradle `--build-cache`: 5317 ms | — | **3.8 ms** (1530x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 400 ms | 150 ms | 388 ms | `ccache`: 142 ms | **312 ms** (1.24x) | **4.2 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 253 ms | 111 ms | 253 ms | `sccache`: n/a | **122 ms** (2.1x) | **5.5 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5411 ms | 5226 ms | 5411 ms | Gradle `--build-cache`: 4990 ms | — | **4.9 ms** (1104x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 339 ms | 99 ms | 344 ms | `ccache`: 105 ms | **105 ms** (3.3x) | **0.7 ms** (471x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 140 ms | 47 ms | 130 ms | `sccache`: 106 ms | **65 ms** (2.0x) | **1.6 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3749 ms | 3921 ms | 3749 ms | Gradle `--build-cache`: 3671 ms | — | **0.8 ms** (4628x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 378 ms | 143 ms | 373 ms | `ccache`: 145 ms | **144 ms** (2.6x) | **1.1 ms** (342x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 102 ms | 227 ms | `sccache`: 204 ms | **114 ms** (2.0x) | **1.9 ms** (120x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5007 ms | 4907 ms | 5007 ms | Gradle `--build-cache`: 4508 ms | — | **1.2 ms** (4172x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1125 ms | 238 ms | 1072 ms | `ccache`: 353 ms | **331 ms** (3.2x) | **2.6 ms** (406x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 448 ms | 174 ms | 442 ms | `sccache`: 488 ms | **385 ms** (1.15x) | **3.5 ms** (126x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4866 ms | 4341 ms | 4866 ms | Gradle `--build-cache`: 3998 ms | — | **2.9 ms** (1672x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2322 ms | 317 ms | 2310 ms | `ccache`: 477 ms | **2403 ms** (0.96x) | **10.7 ms** (217x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 534 ms | 244 ms | 541 ms | `sccache`: n/a | **331 ms** (1.6x) | **9.6 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8211 ms | 8120 ms | 8211 ms | Gradle `--build-cache`: 7681 ms | — | **17.1 ms** (480x) |

Total archived runs in [`history.json`](history.json): **84**.
