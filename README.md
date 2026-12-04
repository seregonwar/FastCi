# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`d510f9a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,793** (20x) | **10,148** (10.0x) | **1,048** (1.8x) MB/s | 315 MB/s | 105.9 -> **15.9 us** (6.7x) | 103.5 -> **9.4 ms** (**11x**) | 1x | 18.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,554** (25x) | **7,823** (8.0x) | **733** (1.25x) MB/s | 304 MB/s | 97.7 -> **17.9 us** (5.5x) | 131.5 -> **11.2 ms** (**12x**) | 1x | 51.4 MiB |
| **Linux x64 (GCC)** | ASM | **7,923** (21x) | **40,172** (14x) | **1,272** (2.1x) MB/s | 1,912 MB/s | 46.1 -> **9.4 us** (4.9x) | 18.6 -> **2.7 ms** (**6.9x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,596** (47x) | **12,590** (4.1x) | **877** (1.24x) MB/s | 2,182 MB/s | 53.9 -> **8.3 us** (6.5x) | 22.0 -> **2.2 ms** (**10.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,186** (24x) | **15,152** (6.0x) | **1,135** (1.7x) MB/s | 689 MB/s | 56.8 -> **32.5 us** (1.7x) | 38.9 -> **6.0 ms** (**6.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,194** (21x) | **43,150** (25x) | **1,466** (2.0x) MB/s | 592 MB/s | 71.8 -> **22.6 us** (3.2x) | 491.1 -> **29.3 ms** (**17x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.4x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.0ms -> 9.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,194 MB/s**, SSE2 `find_byte` **43,150 MB/s**, statcache **71.8 -> 22.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **491.1 ms** to **29.3 ms** (**16.8x faster**, saving **923.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 599 ms | 171 ms | 590 ms | `ccache`: 174 ms · `sccache`: 194 ms | **225 ms** (2.6x) | **3.6 ms** (163x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 229 ms | 85 ms | 230 ms | `sccache`: 218 ms | **154 ms** (1.49x) | **5.0 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 6085 ms | 5836 ms | 6085 ms | Gradle `--build-cache`: 5502 ms | — | **4.0 ms** (1533x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 441 ms | 141 ms | 367 ms | `ccache`: 134 ms · `sccache`: 155 ms | **178 ms** (2.1x) | **4.4 ms** (83x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 104 ms | 233 ms | `sccache`: 217 ms | **169 ms** (1.38x) | **4.6 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5170 ms | 4994 ms | 5170 ms | Gradle `--build-cache`: 4622 ms | — | **3.7 ms** (1382x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 540 ms | 159 ms | 537 ms | `ccache`: 161 ms · `sccache`: 177 ms | **173 ms** (3.1x) | **1.4 ms** (384x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 206 ms | 75 ms | 204 ms | `sccache`: 184 ms | **109 ms** (1.9x) | **2.2 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5402 ms | 5309 ms | 5402 ms | Gradle `--build-cache`: 4977 ms | — | **1.7 ms** (3254x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 410 ms | 149 ms | 678 ms | `ccache`: 144 ms · `sccache`: 168 ms | **164 ms** (4.1x) | **1.3 ms** (522x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 258 ms | 114 ms | 250 ms | `sccache`: 230 ms | **150 ms** (1.7x) | **2.0 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5728 ms | 5403 ms | 5728 ms | Gradle `--build-cache`: 5035 ms | — | **1.3 ms** (4372x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 814 ms | 179 ms | 679 ms | `ccache`: 327 ms · `sccache`: 274 ms | **321 ms** (2.1x) | **3.5 ms** (195x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 507 ms | 278 ms | 519 ms | `sccache`: 465 ms | **385 ms** (1.35x) | **2.4 ms** (213x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5058 ms | 4536 ms | 5058 ms | Gradle `--build-cache`: 4847 ms | — | **3.0 ms** (1715x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1728 ms | 243 ms | 1630 ms | `ccache`: 372 ms · `sccache`: 1419 ms | **380 ms** (4.3x) | **6.3 ms** (258x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 755 ms | 197 ms | 415 ms | `sccache`: 604 ms | **302 ms** (1.38x) | **6.2 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6102 ms | 5883 ms | 6102 ms | Gradle `--build-cache`: 5410 ms | — | **10.3 ms** (591x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **144**.
