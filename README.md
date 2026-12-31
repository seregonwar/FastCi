# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1be19ba`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,999** (21x) | **16,087** (16x) | **1,039** (1.8x) MB/s | 344 MB/s | 100.1 -> **17.2 us** (5.8x) | 97.1 -> **9.0 ms** (**11x**) | 1x | 25.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,299** (24x) | **8,076** (8.0x) | **738** (1.22x) MB/s | 295 MB/s | 94.3 -> **14.0 us** (6.7x) | 141.2 -> **11.6 ms** (**12x**) | 1x | 52.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,841** (20x) | **45,226** (14x) | **1,528** (2.1x) MB/s | 2,249 MB/s | 41.5 -> **9.2 us** (4.5x) | 21.3 -> **2.1 ms** (**10.0x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,724** (48x) | **12,525** (4.0x) | **877** (1.24x) MB/s | 2,257 MB/s | 51.5 -> **8.3 us** (6.2x) | 18.5 -> **2.1 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,105** (21x) | **15,915** (5.9x) | **1,035** (1.6x) MB/s | 883 MB/s | 60.3 -> **12.9 us** (4.7x) | 42.3 -> **6.5 ms** (**6.5x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,463** (19x) | **34,965** (13x) | **1,085** (1.9x) MB/s | 453 MB/s | 88.3 -> **23.7 us** (3.7x) | 295.3 -> **29.6 ms** (**10.0x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.0ms -> 9.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,463 MB/s**, SSE2 `find_byte` **34,965 MB/s**, statcache **88.3 -> 23.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **295.3 ms** to **29.6 ms** (**10.0x faster**, saving **531.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 550 ms | 157 ms | 562 ms | `ccache`: 160 ms · `sccache`: 179 ms | **189 ms** (3.0x) | **3.3 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 199 ms | 74 ms | 200 ms | `sccache`: 183 ms | **76 ms** (2.6x) | **4.2 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5632 ms | 5413 ms | 5632 ms | Gradle `--build-cache`: 5202 ms | — | **3.7 ms** (1526x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 521 ms | 139 ms | 374 ms | `ccache`: 135 ms · `sccache`: 152 ms | **169 ms** (2.2x) | **4.9 ms** (77x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 231 ms | 102 ms | 227 ms | `sccache`: 209 ms | **74 ms** (3.1x) | **4.8 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5017 ms | 4901 ms | 5017 ms | Gradle `--build-cache`: 4551 ms | — | **4.3 ms** (1153x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 445 ms | 149 ms | 449 ms | `ccache`: 147 ms · `sccache`: 159 ms | **136 ms** (3.3x) | **1.5 ms** (307x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 178 ms | 67 ms | 176 ms | `sccache`: 172 ms | **49 ms** (3.6x) | **2.0 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4344 ms | 4344 ms | 4344 ms | Gradle `--build-cache`: 3978 ms | — | **1.4 ms** (3081x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 384 ms | 142 ms | 386 ms | `ccache`: 135 ms · `sccache`: 157 ms | **131 ms** (2.9x) | **1.2 ms** (319x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 102 ms | 232 ms | `sccache`: 213 ms | **51 ms** (4.6x) | **1.7 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5059 ms | 4909 ms | 5059 ms | Gradle `--build-cache`: 4643 ms | — | **1.2 ms** (4080x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 590 ms | 134 ms | 521 ms | `ccache`: 228 ms · `sccache`: 206 ms | **171 ms** (3.0x) | **2.0 ms** (258x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 389 ms | 167 ms | 393 ms | `sccache`: 364 ms | **139 ms** (2.8x) | **2.4 ms** (164x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3902 ms | 3455 ms | 3902 ms | Gradle `--build-cache`: 3889 ms | — | **4.9 ms** (803x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2108 ms | 280 ms | 2104 ms | `ccache`: 376 ms · `sccache`: 1039 ms | **318 ms** (6.6x) | **6.9 ms** (305x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 534 ms | 235 ms | 539 ms | `sccache`: 683 ms | **221 ms** (2.4x) | **7.0 ms** (77x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8136 ms | 7850 ms | 8136 ms | Gradle `--build-cache`: 7299 ms | — | **14.1 ms** (579x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **178**.
