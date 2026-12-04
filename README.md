# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`38dd21e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,528** (26x) | **22,478** (18x) | **1,312** (1.9x) MB/s | 473 MB/s | 91.2 -> **7.9 us** (12x) | 63.9 -> **6.5 ms** (**9.9x**) | 1x | 23.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,583** (25x) | **7,521** (7.9x) | **734** (1.19x) MB/s | 297 MB/s | 169.3 -> **10.7 us** (16x) | 149.1 -> **12.6 ms** (**12x**) | 1x | 47.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,799** (20x) | **35,932** (13x) | **1,266** (2.1x) MB/s | 1,797 MB/s | 45.2 -> **7.1 us** (6.4x) | 20.1 -> **3.0 ms** (**6.7x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,877** (53x) | **16,828** (5.6x) | **1,011** (1.25x) MB/s | 3,090 MB/s | 39.3 -> **2.8 us** (14x) | 10.7 -> **1.2 ms** (**8.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,842** (19x) | **15,810** (6.9x) | **1,279** (1.7x) MB/s | 1,704 MB/s | 52.2 -> **10.5 us** (5.0x) | 38.7 -> **6.9 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,916** (21x) | **26,513** (19x) | **782** (1.31x) MB/s | 474 MB/s | 114.9 -> **35.4 us** (3.3x) | 624.9 -> **45.5 ms** (**14x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 25.6x -> 19.3x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.1ms -> 45.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,916 MB/s**, SSE2 `find_byte` **26,513 MB/s**, statcache **114.9 -> 35.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **624.9 ms** to **45.5 ms** (**13.7x faster**, saving **1158.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 551 ms | 106 ms | 350 ms | `ccache`: 106 ms · `sccache`: 119 ms | **125 ms** (2.8x) | **2.6 ms** (134x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 54 ms | 147 ms | `sccache`: 130 ms | **92 ms** (1.6x) | **3.5 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4236 ms | 4184 ms | 4236 ms | Gradle `--build-cache`: 3859 ms | — | **2.1 ms** (1970x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 413 ms | 142 ms | 390 ms | `ccache`: 142 ms · `sccache`: 156 ms | **174 ms** (2.2x) | **4.2 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 106 ms | 236 ms | `sccache`: 221 ms | **174 ms** (1.36x) | **5.4 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5047 ms | 5063 ms | 5047 ms | Gradle `--build-cache`: 4583 ms | — | **4.3 ms** (1185x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 574 ms | 167 ms | 565 ms | `ccache`: 172 ms · `sccache`: 192 ms | **159 ms** (3.6x) | **1.4 ms** (412x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 211 ms | 79 ms | 213 ms | `sccache`: 202 ms | **119 ms** (1.8x) | **2.6 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5898 ms | 5473 ms | 5898 ms | Gradle `--build-cache`: 5128 ms | — | **1.7 ms** (3511x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 242 ms | 82 ms | 239 ms | `ccache`: 79 ms · `sccache`: 89 ms | **83 ms** (2.9x) | **0.7 ms** (323x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 150 ms | 131 ms | 151 ms | `sccache`: 132 ms | **91 ms** (1.7x) | **1.3 ms** (116x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2547 ms | 2578 ms | 2547 ms | Gradle `--build-cache`: 2372 ms | — | **0.8 ms** (3032x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 565 ms | 131 ms | 546 ms | `ccache`: 303 ms · `sccache`: 248 ms | **225 ms** (2.4x) | **1.8 ms** (303x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 383 ms | 139 ms | 433 ms | `sccache`: 342 ms | **249 ms** (1.7x) | **2.4 ms** (183x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3605 ms | 3430 ms | 3605 ms | Gradle `--build-cache`: 3026 ms | — | **8.6 ms** (419x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2320 ms | 294 ms | 2280 ms | `ccache`: 626 ms · `sccache`: 1565 ms | **394 ms** (5.8x) | **11.1 ms** (205x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 543 ms | 258 ms | 529 ms | `sccache`: 785 ms | **410 ms** (1.29x) | **9.2 ms** (58x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8155 ms | 7876 ms | 8155 ms | Gradle `--build-cache`: 7444 ms | — | **16.1 ms** (506x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **132**.
