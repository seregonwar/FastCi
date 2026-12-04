# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`58500c9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,656** (26x) | **20,893** (19x) | **1,221** (1.9x) MB/s | 420 MB/s | 146.8 -> **13.9 us** (11x) | 77.0 -> **8.0 ms** (**9.7x**) | 1x | 22.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,500** (25x) | **7,994** (8.4x) | **737** (1.17x) MB/s | 307 MB/s | 158.0 -> **15.6 us** (10x) | 136.2 -> **12.5 ms** (**11x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **8,932** (21x) | **50,345** (15x) | **1,375** (2.0x) MB/s | 1,730 MB/s | 44.8 -> **7.5 us** (6.0x) | 15.6 -> **1.8 ms** (**8.8x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,977** (53x) | **16,621** (5.5x) | **1,011** (1.26x) MB/s | 3,042 MB/s | 42.8 -> **6.3 us** (6.8x) | 10.4 -> **1.2 ms** (**8.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,398** (23x) | **16,575** (6.3x) | **1,005** (1.42x) MB/s | 700 MB/s | 73.1 -> **13.6 us** (5.4x) | 44.0 -> **7.6 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,975** (21x) | **39,344** (13x) | **1,229** (2.1x) MB/s | 487 MB/s | 114.0 -> **36.6 us** (3.1x) | 467.6 -> **49.0 ms** (**9.6x**) | 2x | 5.6 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 7.6ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 33.1ms -> 49.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,975 MB/s**, SSE2 `find_byte` **39,344 MB/s**, statcache **114.0 -> 36.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **467.6 ms** to **49.0 ms** (**9.6x faster**, saving **837.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 446 ms | 118 ms | 454 ms | `ccache`: 117 ms · `sccache`: 140 ms | **148 ms** (3.1x) | **3.1 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 181 ms | 66 ms | 174 ms | `sccache`: 141 ms | **102 ms** (1.7x) | **4.3 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4773 ms | 4405 ms | 4773 ms | Gradle `--build-cache`: 4252 ms | — | **2.4 ms** (2022x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 366 ms | 136 ms | 362 ms | `ccache`: 133 ms · `sccache`: 149 ms | **167 ms** (2.2x) | **4.2 ms** (87x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 104 ms | 231 ms | `sccache`: 202 ms | **160 ms** (1.45x) | **4.7 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4938 ms | 4875 ms | 4938 ms | Gradle `--build-cache`: 4531 ms | — | **4.5 ms** (1088x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 395 ms | 99 ms | 392 ms | `ccache`: 95 ms · `sccache`: 112 ms | **95 ms** (4.1x) | **0.9 ms** (431x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 50 ms | 142 ms | `sccache`: 120 ms | **70 ms** (2.0x) | **1.7 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4283 ms | 4039 ms | 4283 ms | Gradle `--build-cache`: 3752 ms | — | **0.9 ms** (4812x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 236 ms | 78 ms | 236 ms | `ccache`: 75 ms · `sccache`: 86 ms | **69 ms** (3.4x) | **0.8 ms** (285x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 142 ms | 66 ms | 142 ms | `sccache`: 124 ms | **85 ms** (1.7x) | **1.3 ms** (111x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2541 ms | 2487 ms | 2541 ms | Gradle `--build-cache`: 2305 ms | — | **0.8 ms** (2989x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 952 ms | 243 ms | 925 ms | `ccache`: 268 ms · `sccache`: 262 ms | **260 ms** (3.6x) | **2.9 ms** (325x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 462 ms | 190 ms | 409 ms | `sccache`: 549 ms | **493 ms** (0.83x) | **3.7 ms** (111x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6239 ms | 4540 ms | 6239 ms | Gradle `--build-cache`: 4962 ms | — | **2.6 ms** (2354x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2269 ms | 286 ms | 2249 ms | `ccache`: 506 ms · `sccache`: 1536 ms | **352 ms** (6.4x) | **9.2 ms** (244x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 511 ms | 235 ms | 521 ms | `sccache`: 743 ms | **388 ms** (1.34x) | **9.2 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8172 ms | 7993 ms | 8172 ms | Gradle `--build-cache`: 7487 ms | — | **16.6 ms** (493x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **140**.
