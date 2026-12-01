# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`4bd21b9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,934** (21x) | **20,346** (18x) | **1,316** (1.8x) MB/s | 453 MB/s | 115.7 -> **2.0 us** (58x) | 150.1 -> **7.8 ms** (**19x**) | 1x | 24.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,355** (24x) | **8,061** (8.3x) | **739** (1.22x) MB/s | 319 MB/s | 164.7 -> **1.3 us** (130x) | 144.5 -> **10.2 ms** (**14x**) | 1x | 48.0 MiB |
| **Linux x64 (GCC)** | ASM | **7,141** (20x) | **41,866** (15x) | **1,136** (2.1x) MB/s | 1,194 MB/s | 39.3 -> **0.6 us** (63x) | 34.7 -> **2.2 ms** (**16x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,667** (47x) | **12,629** (4.3x) | **874** (1.23x) MB/s | 2,484 MB/s | 44.6 -> **0.7 us** (67x) | 20.4 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,605** (26x) | **6,472** (3.9x) | **931** (1.43x) MB/s | 973 MB/s | 58.4 -> **1.5 us** (39x) | 55.6 -> **7.0 ms** (**7.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,971** (21x) | **36,969** (15x) | **1,219** (2.1x) MB/s | 482 MB/s | 81.2 -> **8.3 us** (9.8x) | 471.5 -> **43.4 ms** (**11x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,971 MB/s**, SSE2 `find_byte` **36,969 MB/s**, statcache **81.2 -> 8.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **471.5 ms** to **43.4 ms** (**10.9x faster**, saving **856.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 837 ms | 200 ms | 933 ms | `ccache`: 158 ms | **235 ms** (4.0x) | **2.7 ms** (340x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 198 ms | 72 ms | 198 ms | `sccache`: n/a | **75 ms** (2.6x) | **4.0 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4569 ms | 4409 ms | 4569 ms | Gradle `--build-cache`: 4412 ms | — | **3.0 ms** (1523x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 358 ms | 134 ms | 357 ms | `ccache`: 130 ms | **155 ms** (2.3x) | **3.4 ms** (106x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 214 ms | 98 ms | 218 ms | `sccache`: n/a | **74 ms** (2.9x) | **4.1 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4735 ms | 4594 ms | 4735 ms | Gradle `--build-cache`: 4263 ms | — | **3.6 ms** (1304x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 555 ms | 175 ms | 556 ms | `ccache`: 166 ms | **155 ms** (3.6x) | **1.0 ms** (550x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 238 ms | 85 ms | 236 ms | `sccache`: 211 ms | **74 ms** (3.2x) | **2.8 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 6129 ms | 6407 ms | 6129 ms | Gradle `--build-cache`: 5623 ms | — | **1.3 ms** (4864x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 139 ms | 361 ms | `ccache`: 132 ms | **124 ms** (2.9x) | **0.9 ms** (392x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 223 ms | 99 ms | 219 ms | `sccache`: 195 ms | **53 ms** (4.1x) | **1.7 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4872 ms | 4699 ms | 4872 ms | Gradle `--build-cache`: 4449 ms | — | **1.1 ms** (4511x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 883 ms | 230 ms | 847 ms | `ccache`: 482 ms | **311 ms** (2.7x) | **2.0 ms** (421x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 542 ms | 220 ms | 480 ms | `sccache`: 659 ms | **207 ms** (2.3x) | **2.9 ms** (167x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6525 ms | 5356 ms | 6525 ms | Gradle `--build-cache`: 6007 ms | — | **4.0 ms** (1635x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2310 ms | 304 ms | 2293 ms | `ccache`: 428 ms | **2334 ms** (0.98x) | **7.3 ms** (314x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 503 ms | 239 ms | 505 ms | `sccache`: n/a | **200 ms** (2.5x) | **8.2 ms** (61x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8042 ms | 7871 ms | 8042 ms | Gradle `--build-cache`: 8627 ms | — | **17.8 ms** (451x) |

Total archived runs in [`history.json`](history.json): **31**.
