# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`99b5b8e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,463** (26x) | **22,307** (18x) | **1,293** (1.8x) MB/s | 505 MB/s | 66.3 -> **8.6 us** (7.7x) | 55.7 -> **5.6 ms** (**10.0x**) | 1x | 21.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,476** (25x) | **7,918** (7.9x) | **737** (1.19x) MB/s | 313 MB/s | 99.2 -> **17.1 us** (5.8x) | 148.5 -> **10.7 ms** (**14x**) | 1x | 51.8 MiB |
| **Linux x64 (GCC)** | ASM | **10,424** (20x) | **66,666** (16x) | **1,464** (3.2x) MB/s | 2,563 MB/s | 41.7 -> **7.7 us** (5.4x) | 15.2 -> **2.0 ms** (**7.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,828** (46x) | **12,638** (4.0x) | **875** (1.24x) MB/s | 2,335 MB/s | 52.3 -> **8.3 us** (6.3x) | 18.3 -> **2.0 ms** (**8.9x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,495** (22x) | **16,393** (5.9x) | **1,172** (1.6x) MB/s | 1,112 MB/s | 53.3 -> **12.0 us** (4.5x) | 29.3 -> **4.6 ms** (**6.4x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,116** (21x) | **30,349** (20x) | **1,215** (2.1x) MB/s | 479 MB/s | 112.3 -> **36.5 us** (3.1x) | 416.9 -> **42.6 ms** (**9.8x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 38.0x -> 24.7x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 7.5ms -> 10.7ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.3ms -> 42.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,116 MB/s**, SSE2 `find_byte` **30,349 MB/s**, statcache **112.3 -> 36.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **416.9 ms** to **42.6 ms** (**9.8x faster**, saving **748.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 499 ms | 105 ms | 359 ms | `ccache`: 104 ms · `sccache`: 118 ms | **121 ms** (3.0x) | **2.2 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 151 ms | 55 ms | 146 ms | `sccache`: 126 ms | **91 ms** (1.6x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4188 ms | 4005 ms | 4188 ms | Gradle `--build-cache`: 3374 ms | — | **2.2 ms** (1887x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 394 ms | 142 ms | 385 ms | `ccache`: 137 ms · `sccache`: 155 ms | **174 ms** (2.2x) | **4.5 ms** (86x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 99 ms | 224 ms | `sccache`: 213 ms | **170 ms** (1.32x) | **5.1 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5283 ms | 5267 ms | 5283 ms | Gradle `--build-cache`: 4789 ms | — | **4.3 ms** (1237x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 128 ms | 372 ms | `ccache`: 142 ms · `sccache`: 142 ms | **125 ms** (3.0x) | **1.3 ms** (291x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 166 ms | 64 ms | 169 ms | `sccache`: 162 ms | **90 ms** (1.9x) | **1.9 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3918 ms | 3597 ms | 3918 ms | Gradle `--build-cache`: 3566 ms | — | **1.3 ms** (2946x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 392 ms | 146 ms | 403 ms | `ccache`: 142 ms · `sccache`: 164 ms | **139 ms** (2.9x) | **1.3 ms** (317x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 248 ms | 115 ms | 261 ms | `sccache`: 225 ms | **152 ms** (1.7x) | **2.0 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5636 ms | 5536 ms | 5636 ms | Gradle `--build-cache`: 5111 ms | — | **1.4 ms** (4114x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 694 ms | 145 ms | 672 ms | `ccache`: 261 ms · `sccache`: 324 ms | **286 ms** (2.3x) | **2.0 ms** (339x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 639 ms | 258 ms | 637 ms | `sccache`: 578 ms | **442 ms** (1.44x) | **7.4 ms** (86x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 10378 ms | 8450 ms | 10378 ms | Gradle `--build-cache`: 4931 ms | — | **4.4 ms** (2375x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2249 ms | 274 ms | 2212 ms | `ccache`: 386 ms · `sccache`: 984 ms | **338 ms** (6.5x) | **9.2 ms** (240x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 507 ms | 227 ms | 500 ms | `sccache`: 644 ms | **383 ms** (1.31x) | **8.9 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8034 ms | 7725 ms | 8034 ms | Gradle `--build-cache`: 7326 ms | — | **15.9 ms** (504x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **156**.
