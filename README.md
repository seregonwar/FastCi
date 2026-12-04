# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a4b1bd5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,797** (22x) | **14,025** (14x) | **1,050** (1.8x) MB/s | 330 MB/s | 174.2 -> **17.5 us** (9.9x) | 97.3 -> **10.8 ms** (**9.0x**) | 1x | 27.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,242** (24x) | **7,993** (8.2x) | **732** (1.23x) MB/s | 305 MB/s | 192.9 -> **17.1 us** (11x) | 154.7 -> **11.8 ms** (**13x**) | 1x | 45.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,900** (20x) | **44,680** (13x) | **1,533** (2.1x) MB/s | 2,237 MB/s | 42.2 -> **8.9 us** (4.7x) | 17.2 -> **2.3 ms** (**7.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,809** (48x) | **12,631** (4.0x) | **877** (1.24x) MB/s | 2,462 MB/s | 52.3 -> **8.2 us** (6.4x) | 16.2 -> **2.2 ms** (**7.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,792** (23x) | **17,291** (5.9x) | **1,271** (1.7x) MB/s | 1,439 MB/s | 53.7 -> **11.2 us** (4.8x) | 28.8 -> **4.5 ms** (**6.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,059** (21x) | **45,489** (13x) | **1,466** (2.0x) MB/s | 601 MB/s | 78.3 -> **21.8 us** (3.6x) | 428.4 -> **33.1 ms** (**13x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.5ms -> 10.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,059 MB/s**, SSE2 `find_byte` **45,489 MB/s**, statcache **78.3 -> 21.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **428.4 ms** to **33.1 ms** (**12.9x faster**, saving **790.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 576 ms | 167 ms | 570 ms | `ccache`: 170 ms · `sccache`: 188 ms | **203 ms** (2.8x) | **4.0 ms** (142x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 208 ms | 77 ms | 206 ms | `sccache`: 190 ms | **136 ms** (1.5x) | **4.7 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5673 ms | 5373 ms | 5673 ms | Gradle `--build-cache`: 5335 ms | — | **3.2 ms** (1751x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 432 ms | 166 ms | 447 ms | `ccache`: 144 ms · `sccache`: 169 ms | **187 ms** (2.4x) | **5.3 ms** (84x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 253 ms | 113 ms | 251 ms | `sccache`: 231 ms | **181 ms** (1.39x) | **4.9 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5622 ms | 5366 ms | 5622 ms | Gradle `--build-cache`: 5067 ms | — | **4.2 ms** (1339x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 465 ms | 170 ms | 465 ms | `ccache`: 151 ms · `sccache`: 172 ms | **144 ms** (3.2x) | **1.3 ms** (355x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 196 ms | 71 ms | 192 ms | `sccache`: 183 ms | **101 ms** (1.9x) | **2.2 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4573 ms | 4462 ms | 4573 ms | Gradle `--build-cache`: 4218 ms | — | **1.5 ms** (3111x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 371 ms | 141 ms | 374 ms | `ccache`: 132 ms · `sccache`: 155 ms | **135 ms** (2.8x) | **1.2 ms** (304x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 105 ms | 235 ms | `sccache`: 203 ms | **134 ms** (1.8x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5061 ms | 4940 ms | 5061 ms | Gradle `--build-cache`: 4405 ms | — | **1.3 ms** (3923x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 796 ms | 161 ms | 606 ms | `ccache`: 290 ms · `sccache`: 265 ms | **281 ms** (2.2x) | **1.8 ms** (340x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 399 ms | 158 ms | 364 ms | `sccache`: 635 ms | **393 ms** (0.93x) | **2.5 ms** (147x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4288 ms | 3574 ms | 4288 ms | Gradle `--build-cache`: 4106 ms | — | **2.8 ms** (1537x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1624 ms | 212 ms | 1608 ms | `ccache`: 839 ms · `sccache`: 1233 ms | **245 ms** (6.6x) | **6.3 ms** (256x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 429 ms | 186 ms | 413 ms | `sccache`: 600 ms | **305 ms** (1.35x) | **6.3 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6421 ms | 6061 ms | 6421 ms | Gradle `--build-cache`: 6052 ms | — | **10.7 ms** (603x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **139**.
