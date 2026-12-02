# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`d9d2d0a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **6,994** (21x) | **14,510** (16x) | **1,031** (1.8x) MB/s | 351 MB/s | 158.7 -> **23.3 us** (6.8x) | 105.5 -> **10.1 ms** (**10x**) | 1x | 23.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,397** (24x) | **7,694** (7.7x) | **738** (1.21x) MB/s | 287 MB/s | 189.5 -> **15.7 us** (12x) | 152.8 -> **12.6 ms** (**12x**) | 1x | 49.7 MiB |
| **Linux x64 (GCC)** | ASM | **10,133** (21x) | **65,785** (17x) | **968** (1.23x) MB/s | 2,537 MB/s | 31.9 -> **4.2 us** (7.7x) | 21.8 -> **1.4 ms** (**16x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,348** (49x) | **12,729** (4.3x) | **877** (1.24x) MB/s | 2,422 MB/s | 49.7 -> **6.1 us** (8.1x) | 20.2 -> **2.1 ms** (**9.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,973** (28x) | **9,441** (4.0x) | **925** (1.8x) MB/s | 514 MB/s | 77.4 -> **15.6 us** (5.0x) | 51.1 -> **7.4 ms** (**6.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,625** (21x) | **60,393** (15x) | **1,413** (3.1x) MB/s | 739 MB/s | 76.7 -> **26.0 us** (2.9x) | 436.0 -> **24.8 ms** (**18x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.7x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.4ms -> 10.1ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 7.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,625 MB/s**, SSE2 `find_byte` **60,393 MB/s**, statcache **76.7 -> 26.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **436.0 ms** to **24.8 ms** (**17.6x faster**, saving **822.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 561 ms | 178 ms | 559 ms | `ccache`: 179 ms | **404 ms** (1.38x) | **3.6 ms** (156x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 217 ms | 83 ms | 220 ms | `sccache`: n/a | **122 ms** (1.8x) | **4.9 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5458 ms | 5401 ms | 5458 ms | Gradle `--build-cache`: 4912 ms | — | **3.7 ms** (1475x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 544 ms | 142 ms | 370 ms | `ccache`: 137 ms | **618 ms** (0.60x) | **4.0 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 102 ms | 231 ms | `sccache`: n/a | **125 ms** (1.8x) | **5.2 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5166 ms | 5002 ms | 5166 ms | Gradle `--build-cache`: 4576 ms | — | **4.1 ms** (1266x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 362 ms | 106 ms | 339 ms | `ccache`: 105 ms | **112 ms** (3.0x) | **0.8 ms** (418x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 155 ms | 52 ms | 147 ms | `sccache`: 136 ms | **73 ms** (2.0x) | **1.6 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3921 ms | 3938 ms | 3921 ms | Gradle `--build-cache`: 3266 ms | — | **0.8 ms** (4963x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 141 ms | 1117 ms | `ccache`: 136 ms | **141 ms** (7.9x) | **1.1 ms** (980x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 228 ms | 102 ms | 230 ms | `sccache`: 192 ms | **112 ms** (2.0x) | **1.7 ms** (136x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5046 ms | 5024 ms | 5046 ms | Gradle `--build-cache`: 4471 ms | — | **1.2 ms** (4205x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1225 ms | 306 ms | 1141 ms | `ccache`: 622 ms | **403 ms** (2.8x) | **2.2 ms** (507x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 1178 ms | 374 ms | 830 ms | `sccache`: 694 ms | **366 ms** (2.3x) | **3.7 ms** (223x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9454 ms | 10357 ms | 9454 ms | Gradle `--build-cache`: 7600 ms | — | **9.9 ms** (955x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1397 ms | 226 ms | 1382 ms | `ccache`: 303 ms | **1387 ms** (1.00x) | **6.4 ms** (216x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 407 ms | 190 ms | 412 ms | `sccache`: n/a | **249 ms** (1.7x) | **5.1 ms** (81x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5302 ms | 4801 ms | 5302 ms | Gradle `--build-cache`: 4716 ms | — | **8.8 ms** (604x) |

Total archived runs in [`history.json`](history.json): **58**.
