# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0e2a213`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,858** (21x) | **13,913** (14x) | **1,047** (1.8x) MB/s | 332 MB/s | 108.7 -> **16.3 us** (6.7x) | 92.7 -> **9.5 ms** (**9.8x**) | 1x | 27.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **13,587** (36x) | **12,149** (8.2x) | **936** (1.17x) MB/s | 449 MB/s | 78.0 -> **12.8 us** (6.1x) | 105.6 -> **8.9 ms** (**12x**) | 1x | 68.1 MiB |
| **Linux x64 (GCC)** | ASM | **8,882** (20x) | **44,894** (13x) | **1,524** (2.1x) MB/s | 2,314 MB/s | 41.2 -> **8.9 us** (4.6x) | 16.3 -> **2.3 ms** (**7.1x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,288** (49x) | **12,605** (4.3x) | **878** (1.24x) MB/s | 2,396 MB/s | 51.5 -> **8.1 us** (6.3x) | 14.0 -> **1.8 ms** (**7.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,398** (22x) | **5,512** (2.2x) | **1,150** (1.6x) MB/s | 845 MB/s | 64.2 -> **15.6 us** (4.1x) | 34.4 -> **6.7 ms** (**5.1x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,297** (21x) | **52,609** (14x) | **1,384** (3.1x) MB/s | 676 MB/s | 68.3 -> **17.4 us** (3.9x) | 426.0 -> **20.7 ms** (**21x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.9x -> 20.5x
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.5ms -> 9.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,297 MB/s**, SSE2 `find_byte` **52,609 MB/s**, statcache **68.3 -> 17.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **426.0 ms** to **20.7 ms** (**20.6x faster**, saving **810.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 571 ms | 165 ms | 561 ms | `ccache`: 167 ms · `sccache`: 189 ms | **198 ms** (2.8x) | **4.3 ms** (131x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 206 ms | 79 ms | 208 ms | `sccache`: 191 ms | **85 ms** (2.4x) | **5.9 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5607 ms | 5252 ms | 5607 ms | Gradle `--build-cache`: 5003 ms | — | **4.2 ms** (1335x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 298 ms | 90 ms | 250 ms | `ccache`: 83 ms · `sccache`: 94 ms | **107 ms** (2.3x) | **3.4 ms** (73x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 164 ms | 76 ms | 165 ms | `sccache`: 146 ms | **55 ms** (3.0x) | **3.9 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2795 ms | 2796 ms | 2795 ms | Gradle `--build-cache`: 2568 ms | — | **3.3 ms** (837x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 443 ms | 142 ms | 443 ms | `ccache`: 142 ms · `sccache`: 164 ms | **137 ms** (3.2x) | **1.3 ms** (335x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 180 ms | 69 ms | 180 ms | `sccache`: 168 ms | **48 ms** (3.7x) | **2.1 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4383 ms | 4301 ms | 4383 ms | Gradle `--build-cache`: 3987 ms | — | **1.4 ms** (3065x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 344 ms | 126 ms | 332 ms | `ccache`: 122 ms · `sccache`: 139 ms | **116 ms** (2.9x) | **1.1 ms** (296x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 211 ms | 95 ms | 208 ms | `sccache`: 181 ms | **43 ms** (4.8x) | **1.7 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4451 ms | 4377 ms | 4451 ms | Gradle `--build-cache`: 4056 ms | — | **1.1 ms** (3974x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 998 ms | 225 ms | 856 ms | `ccache`: 419 ms · `sccache`: 450 ms | **290 ms** (2.9x) | **4.3 ms** (198x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 550 ms | 196 ms | 507 ms | `sccache`: 538 ms | **182 ms** (2.8x) | **3.4 ms** (149x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6872 ms | 6213 ms | 6872 ms | Gradle `--build-cache`: 5292 ms | — | **3.7 ms** (1867x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1327 ms | 200 ms | 1346 ms | `ccache`: 316 ms · `sccache`: 715 ms | **227 ms** (5.9x) | **5.0 ms** (268x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 507 ms | 171 ms | 394 ms | `sccache`: 502 ms | **163 ms** (2.4x) | **4.9 ms** (80x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5148 ms | 5130 ms | 5148 ms | Gradle `--build-cache`: 4727 ms | — | **8.8 ms** (585x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **213**.
