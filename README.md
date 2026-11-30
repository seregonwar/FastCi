# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b761e08`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **6,910** (21x) | **14,592** (16x) | 459 MB/s | 353 MB/s | 258.4 -> **2.5 us** (102x) | 103.4 -> **9.2 ms** (**11x**) | 1x | 21.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,307** (24x) | **7,838** (7.7x) | 364 MB/s | 301 MB/s | 265.5 -> **1.2 us** (213x) | 158.3 -> **12.0 ms** (**13x**) | 1x | 57.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,347** (21x) | **61,772** (17x) | 704 MB/s | 2,603 MB/s | 55.9 -> **0.4 us** (133x) | 16.5 -> **1.2 ms** (**14x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,090** (44x) | **12,487** (4.2x) | 364 MB/s | 2,240 MB/s | 102.6 -> **0.8 us** (130x) | 29.0 -> **2.1 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,515** (21x) | **5,685** (2.9x) | 309 MB/s | 838 MB/s | 184.2 -> **2.7 us** (69x) | 47.8 -> **6.4 ms** (**7.5x**) | 10x | 2.3 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,985** (21x) | **22,455** (9.6x) | 501 MB/s | 473 MB/s | 134.0 -> **4.8 us** (28x) | 429.7 -> **48.8 ms** (**8.8x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 27.9x -> 21.1x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 22.0ms -> 48.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,985 MB/s**, SSE2 `find_byte` **22,455 MB/s**, statcache **134.0 -> 4.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **429.7 ms** to **48.8 ms** (**8.8x faster**, saving **761.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 627 ms | 176 ms | 550 ms | `ccache`: 177 ms | **199 ms** (2.8x) | **3.0 ms** (183x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 220 ms | 84 ms | 222 ms | `sccache`: n/a | **83 ms** (2.7x) | **5.4 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5765 ms | 5565 ms | 5765 ms | Gradle `--build-cache`: 5005 ms | — | **3.5 ms** (1633x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 606 ms | 219 ms | 374 ms | `ccache`: 138 ms | **160 ms** (2.3x) | **3.4 ms** (109x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 222 ms | 100 ms | 226 ms | `sccache`: n/a | **88 ms** (2.6x) | **5.2 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4876 ms | 4600 ms | 4876 ms | Gradle `--build-cache`: 4211 ms | — | **4.0 ms** (1234x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 359 ms | 112 ms | 361 ms | `ccache`: 110 ms | **103 ms** (3.5x) | **0.6 ms** (591x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 152 ms | 55 ms | 150 ms | `sccache`: 125 ms | **50 ms** (3.0x) | **1.8 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3752 ms | 4006 ms | 3752 ms | Gradle `--build-cache`: 3616 ms | — | **0.7 ms** (5285x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 421 ms | 153 ms | 420 ms | `ccache`: 147 ms | **140 ms** (3.0x) | **1.0 ms** (412x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 259 ms | 220 ms | 260 ms | `sccache`: 240 ms | **60 ms** (4.3x) | **2.4 ms** (110x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5665 ms | 5517 ms | 5665 ms | Gradle `--build-cache`: 5117 ms | — | **1.1 ms** (5058x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 899 ms | 219 ms | 873 ms | `ccache`: 401 ms | **276 ms** (3.2x) | **1.8 ms** (477x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 534 ms | 184 ms | 445 ms | `sccache`: 564 ms | **367 ms** (1.21x) | **3.6 ms** (123x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6015 ms | 5162 ms | 6015 ms | Gradle `--build-cache`: 4625 ms | — | **6.3 ms** (950x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2229 ms | 292 ms | 2277 ms | `ccache`: 412 ms | **435 ms** (5.2x) | **9.3 ms** (245x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 504 ms | 233 ms | 499 ms | `sccache`: n/a | **224 ms** (2.2x) | **10.4 ms** (48x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8219 ms | 8147 ms | 8219 ms | Gradle `--build-cache`: 7588 ms | — | **16.4 ms** (501x) |

Total archived runs in [`history.json`](history.json): **2**.
