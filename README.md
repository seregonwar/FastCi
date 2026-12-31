# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e95c8a5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,660** (21x) | **30,526** (15x) | **1,330** (2.8x) MB/s | 644 MB/s | 76.9 -> **13.5 us** (5.7x) | 69.4 -> **5.2 ms** (**13x**) | 1x | 21.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,295** (24x) | **7,862** (8.0x) | **736** (1.20x) MB/s | 311 MB/s | 96.9 -> **14.9 us** (6.5x) | 132.7 -> **12.3 ms** (**11x**) | 1x | 54.9 MiB |
| **Linux x64 (GCC)** | ASM | **8,757** (21x) | **46,127** (14x) | **1,472** (2.1x) MB/s | 2,263 MB/s | 42.3 -> **9.5 us** (4.4x) | 16.0 -> **2.2 ms** (**7.3x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,814** (48x) | **12,578** (4.5x) | **876** (1.24x) MB/s | 2,373 MB/s | 52.0 -> **8.2 us** (6.3x) | 17.3 -> **2.1 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,936** (21x) | **5,527** (6.0x) | **1,202** (1.8x) MB/s | 349 MB/s | 93.0 -> **12.2 us** (7.6x) | 47.5 -> **8.0 ms** (**5.9x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,282** (21x) | **49,855** (16x) | **1,111** (3.1x) MB/s | 608 MB/s | 84.0 -> **21.8 us** (3.9x) | 399.7 -> **34.9 ms** (**11x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 8.8ms -> 12.3ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.2ms -> 8.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,282 MB/s**, SSE2 `find_byte` **49,855 MB/s**, statcache **84.0 -> 21.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **399.7 ms** to **34.9 ms** (**11.5x faster**, saving **729.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 363 ms | 124 ms | 352 ms | `ccache`: 125 ms · `sccache`: 138 ms | **142 ms** (2.5x) | **2.4 ms** (148x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 162 ms | 169 ms | 163 ms | `sccache`: 157 ms | **61 ms** (2.7x) | **3.4 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3769 ms | 3572 ms | 3769 ms | Gradle `--build-cache`: 3457 ms | — | **2.8 ms** (1356x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 380 ms | 145 ms | 551 ms | `ccache`: 141 ms · `sccache`: 155 ms | **174 ms** (3.2x) | **4.2 ms** (132x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 106 ms | 242 ms | `sccache`: 222 ms | **78 ms** (3.1x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5027 ms | 4969 ms | 5027 ms | Gradle `--build-cache`: 4501 ms | — | **4.5 ms** (1127x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 459 ms | 147 ms | 484 ms | `ccache`: 153 ms · `sccache`: 169 ms | **146 ms** (3.3x) | **1.4 ms** (336x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 195 ms | 75 ms | 198 ms | `sccache`: 188 ms | **53 ms** (3.7x) | **2.1 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4871 ms | 4464 ms | 4871 ms | Gradle `--build-cache`: 4012 ms | — | **1.5 ms** (3247x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 367 ms | 137 ms | 377 ms | `ccache`: 134 ms · `sccache`: 155 ms | **130 ms** (2.9x) | **1.2 ms** (322x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 108 ms | 237 ms | `sccache`: 213 ms | **50 ms** (4.7x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5184 ms | 5121 ms | 5184 ms | Gradle `--build-cache`: 4625 ms | — | **1.2 ms** (4249x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 818 ms | 174 ms | 850 ms | `ccache`: 400 ms · `sccache`: 365 ms | **282 ms** (3.0x) | **3.5 ms** (247x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 558 ms | 227 ms | 614 ms | `sccache`: 523 ms | **214 ms** (2.9x) | **3.6 ms** (172x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6278 ms | 5751 ms | 6278 ms | Gradle `--build-cache`: 5169 ms | — | **3.7 ms** (1711x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1649 ms | 226 ms | 1665 ms | `ccache`: 314 ms · `sccache`: 834 ms | **261 ms** (6.4x) | **5.8 ms** (286x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 467 ms | 205 ms | 458 ms | `sccache`: 565 ms | **183 ms** (2.5x) | **5.9 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6119 ms | 5959 ms | 6119 ms | Gradle `--build-cache`: 5763 ms | — | **10.3 ms** (593x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **194**.
