# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5d36ced`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,346** (26x) | **23,376** (19x) | **1,295** (1.8x) MB/s | 452 MB/s | 97.7 -> **8.0 us** (12x) | 65.2 -> **6.4 ms** (**10x**) | 1x | 21.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,632** (25x) | **7,939** (8.3x) | **737** (1.19x) MB/s | 311 MB/s | 179.1 -> **10.6 us** (17x) | 140.7 -> **11.2 ms** (**13x**) | 1x | 52.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,533** (21x) | **64,224** (17x) | **1,478** (2.0x) MB/s | 2,736 MB/s | 31.6 -> **3.0 us** (11x) | 10.3 -> **1.4 ms** (**7.4x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,663** (49x) | **12,619** (4.3x) | **877** (1.24x) MB/s | 2,313 MB/s | 48.3 -> **4.0 us** (12x) | 14.2 -> **1.8 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,064** (21x) | **15,306** (5.7x) | **1,004** (1.37x) MB/s | 880 MB/s | 66.4 -> **10.2 us** (6.5x) | 59.9 -> **9.7 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,157** (21x) | **35,016** (26x) | **1,136** (2.0x) MB/s | 461 MB/s | 93.4 -> **26.0 us** (3.6x) | 528.4 -> **42.2 ms** (**13x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.9ms -> 9.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,157 MB/s**, SSE2 `find_byte` **35,016 MB/s**, statcache **93.4 -> 26.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **528.4 ms** to **42.2 ms** (**12.5x faster**, saving **972.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 732 ms | 111 ms | 358 ms | `ccache`: 108 ms · `sccache`: 120 ms | **127 ms** (2.8x) | **2.5 ms** (141x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 150 ms | 53 ms | 149 ms | `sccache`: 129 ms | **90 ms** (1.7x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4183 ms | 3742 ms | 4183 ms | Gradle `--build-cache`: 3842 ms | — | **2.1 ms** (2011x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 363 ms | 131 ms | 490 ms | `ccache`: 129 ms · `sccache`: 148 ms | **164 ms** (3.0x) | **4.7 ms** (104x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 219 ms | 99 ms | 224 ms | `sccache`: 198 ms | **158 ms** (1.42x) | **4.9 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4801 ms | 4806 ms | 4801 ms | Gradle `--build-cache`: 4277 ms | — | **3.7 ms** (1312x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 357 ms | 108 ms | 355 ms | `ccache`: 110 ms · `sccache`: 120 ms | **100 ms** (3.6x) | **0.8 ms** (467x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 56 ms | 149 ms | `sccache`: 133 ms | **81 ms** (1.8x) | **1.6 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3845 ms | 4013 ms | 3845 ms | Gradle `--build-cache`: 3368 ms | — | **0.8 ms** (4578x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 345 ms | 128 ms | 345 ms | `ccache`: 119 ms · `sccache`: 139 ms | **117 ms** (2.9x) | **1.0 ms** (338x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 214 ms | 97 ms | 213 ms | `sccache`: 188 ms | **125 ms** (1.7x) | **1.7 ms** (124x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4655 ms | 4528 ms | 4655 ms | Gradle `--build-cache`: 4161 ms | — | **1.1 ms** (4156x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1074 ms | 224 ms | 964 ms | `ccache`: 496 ms · `sccache`: 382 ms | **316 ms** (3.0x) | **2.0 ms** (477x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 814 ms | 307 ms | 680 ms | `sccache`: 1158 ms | **537 ms** (1.27x) | **6.2 ms** (110x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6298 ms | 7579 ms | 6298 ms | Gradle `--build-cache`: 4938 ms | — | **3.0 ms** (2107x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2083 ms | 287 ms | 2093 ms | `ccache`: 455 ms · `sccache`: 1416 ms | **325 ms** (6.4x) | **8.0 ms** (262x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 583 ms | 249 ms | 532 ms | `sccache`: 792 ms | **393 ms** (1.35x) | **8.0 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7829 ms | 7726 ms | 7829 ms | Gradle `--build-cache`: 7198 ms | — | **13.6 ms** (576x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **126**.
