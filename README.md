# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`331cfb8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,469** (21x) | **28,908** (14x) | **1,335** (3.0x) MB/s | 679 MB/s | 108.9 -> **16.6 us** (6.6x) | 80.4 -> **6.4 ms** (**13x**) | 1x | 21.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,495** (25x) | **8,008** (8.2x) | **738** (1.28x) MB/s | 332 MB/s | 159.7 -> **14.1 us** (11x) | 139.5 -> **11.5 ms** (**12x**) | 1x | 54.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,523** (21x) | **61,595** (17x) | **1,478** (2.0x) MB/s | 2,800 MB/s | 33.2 -> **4.1 us** (8.1x) | 10.2 -> **1.4 ms** (**7.3x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,178** (46x) | **12,557** (4.3x) | **876** (1.24x) MB/s | 2,198 MB/s | 51.0 -> **6.3 us** (8.1x) | 17.2 -> **2.2 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,585** (21x) | **20,033** (6.7x) | **1,246** (1.7x) MB/s | 1,901 MB/s | 51.3 -> **12.2 us** (4.2x) | 24.5 -> **5.6 ms** (**4.4x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,997** (21x) | **45,062** (13x) | **1,456** (2.0x) MB/s | 589 MB/s | 87.3 -> **33.2 us** (2.6x) | 382.5 -> **35.1 ms** (**11x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.6x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,997 MB/s**, SSE2 `find_byte` **45,062 MB/s**, statcache **87.3 -> 33.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **382.5 ms** to **35.1 ms** (**10.9x faster**, saving **694.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 483 ms | 129 ms | 387 ms | `ccache`: 132 ms · `sccache`: 148 ms | **257 ms** (1.5x) | **2.5 ms** (156x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 160 ms | 61 ms | 202 ms | `sccache`: 155 ms | **112 ms** (1.8x) | **3.4 ms** (60x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3657 ms | 3530 ms | 3657 ms | Gradle `--build-cache`: 3247 ms | — | **2.9 ms** (1248x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 364 ms | 133 ms | 383 ms | `ccache`: 119 ms · `sccache`: 138 ms | **275 ms** (1.39x) | **5.6 ms** (69x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 212 ms | 98 ms | 218 ms | `sccache`: 189 ms | **146 ms** (1.49x) | **5.1 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4557 ms | 4461 ms | 4557 ms | Gradle `--build-cache`: 4160 ms | — | **3.9 ms** (1175x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 345 ms | 96 ms | 345 ms | `ccache`: 99 ms · `sccache`: 114 ms | **109 ms** (3.2x) | **0.7 ms** (466x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 49 ms | 137 ms | `sccache`: 113 ms | **70 ms** (1.9x) | **1.6 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4026 ms | 3523 ms | 4026 ms | Gradle `--build-cache`: 3460 ms | — | **0.8 ms** (4910x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 384 ms | 145 ms | 387 ms | `ccache`: 141 ms · `sccache`: 162 ms | **144 ms** (2.7x) | **1.2 ms** (323x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 255 ms | 112 ms | 251 ms | `sccache`: 225 ms | **143 ms** (1.8x) | **1.9 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5385 ms | 5309 ms | 5385 ms | Gradle `--build-cache`: 5044 ms | — | **1.3 ms** (4143x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 363 ms | 133 ms | 370 ms | `ccache`: 174 ms · `sccache`: 160 ms | **202 ms** (1.8x) | **2.1 ms** (175x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 329 ms | 131 ms | 323 ms | `sccache`: 300 ms | **208 ms** (1.6x) | **2.1 ms** (155x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2600 ms | 2361 ms | 2600 ms | Gradle `--build-cache`: 2146 ms | — | **2.9 ms** (894x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1622 ms | 221 ms | 1643 ms | `ccache`: 309 ms · `sccache`: 1169 ms | **370 ms** (4.4x) | **7.9 ms** (209x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 419 ms | 192 ms | 412 ms | `sccache`: 594 ms | **316 ms** (1.30x) | **6.8 ms** (61x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6472 ms | 6113 ms | 6472 ms | Gradle `--build-cache`: 7375 ms | — | **17.8 ms** (363x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **118**.
