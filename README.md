# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0583e2f`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,026** (21x) | **15,220** (15x) | **1,047** (1.8x) MB/s | 335 MB/s | 171.6 -> **20.9 us** (8.2x) | 93.7 -> **11.4 ms** (**8.2x**) | 1x | 24.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,559** (25x) | **7,879** (8.3x) | **735** (1.20x) MB/s | 307 MB/s | 177.6 -> **15.9 us** (11x) | 140.9 -> **12.6 ms** (**11x**) | 1x | 56.6 MiB |
| **Linux x64 (GCC)** | ASM | **8,402** (20x) | **42,727** (13x) | **1,472** (2.1x) MB/s | 2,151 MB/s | 45.8 -> **11.0 us** (4.2x) | 16.1 -> **2.5 ms** (**6.5x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,634** (47x) | **12,632** (4.3x) | **879** (1.24x) MB/s | 2,271 MB/s | 50.4 -> **6.1 us** (8.2x) | 19.6 -> **2.2 ms** (**8.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,246** (22x) | **14,423** (5.6x) | **1,152** (1.8x) MB/s | 453 MB/s | 62.5 -> **13.8 us** (4.5x) | 30.3 -> **5.7 ms** (**5.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,539** (21x) | **64,655** (23x) | **1,432** (3.2x) MB/s | 706 MB/s | 77.5 -> **25.5 us** (3.0x) | 444.1 -> **35.5 ms** (**13x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.6ms -> 11.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,539 MB/s**, SSE2 `find_byte` **64,655 MB/s**, statcache **77.5 -> 25.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **444.1 ms** to **35.5 ms** (**12.5x faster**, saving **817.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 555 ms | 155 ms | 542 ms | `ccache`: 158 ms · `sccache`: 179 ms | **380 ms** (1.42x) | **3.4 ms** (158x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 198 ms | 75 ms | 196 ms | `sccache`: 180 ms | **132 ms** (1.49x) | **4.7 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5633 ms | 5336 ms | 5633 ms | Gradle `--build-cache`: 4969 ms | — | **3.6 ms** (1565x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 380 ms | 196 ms | 359 ms | `ccache`: 129 ms · `sccache`: 144 ms | **279 ms** (1.29x) | **4.1 ms** (87x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 103 ms | 229 ms | `sccache`: 204 ms | **158 ms** (1.45x) | **4.9 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5056 ms | 4970 ms | 5056 ms | Gradle `--build-cache`: 4816 ms | — | **4.2 ms** (1198x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 444 ms | 154 ms | 474 ms | `ccache`: 153 ms · `sccache`: 264 ms | **171 ms** (2.8x) | **1.3 ms** (368x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 185 ms | 69 ms | 184 ms | `sccache`: 167 ms | **102 ms** (1.8x) | **2.4 ms** (78x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4457 ms | 4461 ms | 4457 ms | Gradle `--build-cache`: 4097 ms | — | **1.7 ms** (2669x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 393 ms | 144 ms | 391 ms | `ccache`: 141 ms · `sccache`: 164 ms | **145 ms** (2.7x) | **1.2 ms** (326x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 246 ms | 111 ms | 246 ms | `sccache`: 221 ms | **146 ms** (1.7x) | **2.1 ms** (119x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5373 ms | 5321 ms | 5373 ms | Gradle `--build-cache`: 4796 ms | — | **1.2 ms** (4368x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 646 ms | 146 ms | 728 ms | `ccache`: 245 ms · `sccache`: 224 ms | **246 ms** (3.0x) | **2.3 ms** (321x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 438 ms | 207 ms | 396 ms | `sccache`: 492 ms | **423 ms** (0.93x) | **3.2 ms** (125x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4314 ms | 4001 ms | 4314 ms | Gradle `--build-cache`: 3177 ms | — | **2.5 ms** (1732x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1347 ms | 209 ms | 1386 ms | `ccache`: 283 ms · `sccache`: 979 ms | **332 ms** (4.2x) | **5.9 ms** (236x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 396 ms | 180 ms | 401 ms | `sccache`: 543 ms | **299 ms** (1.34x) | **5.2 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5249 ms | 5080 ms | 5249 ms | Gradle `--build-cache`: 4658 ms | — | **8.7 ms** (602x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **120**.
