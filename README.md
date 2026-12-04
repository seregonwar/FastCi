# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`9639b56`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,959** (21x) | **15,984** (16x) | **1,047** (1.8x) MB/s | 336 MB/s | 172.2 -> **17.1 us** (10x) | 96.5 -> **10.3 ms** (**9.4x**) | 1x | 20.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,252** (24x) | **7,985** (8.1x) | **733** (1.22x) MB/s | 301 MB/s | 165.0 -> **13.9 us** (12x) | 163.3 -> **12.7 ms** (**13x**) | 1x | 59.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,617** (21x) | **64,224** (18x) | **1,480** (2.0x) MB/s | 2,725 MB/s | 33.0 -> **4.8 us** (6.8x) | 10.0 -> **1.5 ms** (**6.9x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,008** (46x) | **12,557** (4.0x) | **875** (1.24x) MB/s | 2,119 MB/s | 52.4 -> **8.2 us** (6.4x) | 18.4 -> **2.1 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,444** (21x) | **14,085** (5.7x) | **1,126** (1.6x) MB/s | 1,039 MB/s | 55.7 -> **11.8 us** (4.7x) | 30.0 -> **4.6 ms** (**6.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,908** (21x) | **25,784** (9.3x) | **1,220** (2.1x) MB/s | 445 MB/s | 114.1 -> **35.5 us** (3.2x) | 424.9 -> **42.2 ms** (**10x**) | 2x | 5.7 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.4ms -> 42.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,908 MB/s**, SSE2 `find_byte` **25,784 MB/s**, statcache **114.1 -> 35.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **424.9 ms** to **42.2 ms** (**10.1x faster**, saving **765.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 579 ms | 169 ms | 560 ms | `ccache`: 164 ms · `sccache`: 189 ms | **203 ms** (2.8x) | **3.6 ms** (156x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 207 ms | 79 ms | 207 ms | `sccache`: 189 ms | **135 ms** (1.5x) | **4.8 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5659 ms | 5440 ms | 5659 ms | Gradle `--build-cache`: 5107 ms | — | **3.4 ms** (1664x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 444 ms | 147 ms | 409 ms | `ccache`: 139 ms · `sccache`: 160 ms | **187 ms** (2.2x) | **4.8 ms** (85x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 253 ms | 114 ms | 249 ms | `sccache`: 225 ms | **176 ms** (1.42x) | **5.4 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5266 ms | 5161 ms | 5266 ms | Gradle `--build-cache`: 4929 ms | — | **4.4 ms** (1205x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 346 ms | 94 ms | 347 ms | `ccache`: 95 ms · `sccache`: 113 ms | **94 ms** (3.7x) | **0.9 ms** (404x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 143 ms | 49 ms | 138 ms | `sccache`: 118 ms | **70 ms** (2.0x) | **1.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4101 ms | 3711 ms | 4101 ms | Gradle `--build-cache`: 3665 ms | — | **0.8 ms** (5126x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 143 ms | 376 ms | `ccache`: 137 ms · `sccache`: 160 ms | **134 ms** (2.8x) | **1.3 ms** (299x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 235 ms | 107 ms | 237 ms | `sccache`: 211 ms | **138 ms** (1.7x) | **1.8 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5183 ms | 4995 ms | 5183 ms | Gradle `--build-cache`: 4719 ms | — | **1.3 ms** (3956x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 627 ms | 170 ms | 786 ms | `ccache`: 261 ms · `sccache`: 231 ms | **234 ms** (3.4x) | **2.3 ms** (336x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 735 ms | 235 ms | 445 ms | `sccache`: 597 ms | **498 ms** (0.89x) | **4.5 ms** (100x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4510 ms | 5552 ms | 4510 ms | Gradle `--build-cache`: 3371 ms | — | **4.7 ms** (951x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2301 ms | 299 ms | 2280 ms | `ccache`: 426 ms · `sccache`: 1589 ms | **358 ms** (6.4x) | **10.6 ms** (216x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 584 ms | 250 ms | 544 ms | `sccache`: 778 ms | **407 ms** (1.34x) | **9.8 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8705 ms | 8491 ms | 8705 ms | Gradle `--build-cache`: 8087 ms | — | **19.8 ms** (439x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **137**.
