# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`cfdfbba`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,044** (21x) | **20,084** (17x) | **1,321** (1.8x) MB/s | 447 MB/s | 89.4 -> **16.0 us** (5.6x) | 161.5 -> **6.2 ms** (**26x**) | 1x | 20.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,245** (24x) | **7,977** (8.2x) | **735** (1.20x) MB/s | 308 MB/s | 98.9 -> **17.8 us** (5.6x) | 150.0 -> **13.4 ms** (**11x**) | 1x | 54.8 MiB |
| **Linux x64 (GCC)** | ASM | **8,355** (20x) | **35,439** (11x) | **1,218** (1.9x) MB/s | 1,760 MB/s | 41.7 -> **6.1 us** (6.8x) | 15.1 -> **1.9 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,064** (46x) | **12,641** (4.0x) | **871** (1.24x) MB/s | 2,345 MB/s | 52.2 -> **8.1 us** (6.4x) | 19.4 -> **2.0 ms** (**9.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,542** (23x) | **16,151** (5.8x) | **1,222** (1.7x) MB/s | 1,156 MB/s | 54.6 -> **12.6 us** (4.3x) | 28.5 -> **5.1 ms** (**5.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,079** (21x) | **64,690** (16x) | **1,489** (3.1x) MB/s | 764 MB/s | 61.5 -> **16.6 us** (3.7x) | 449.0 -> **24.2 ms** (**19x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,079 MB/s**, SSE2 `find_byte` **64,690 MB/s**, statcache **61.5 -> 16.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **449.0 ms** to **24.2 ms** (**18.6x faster**, saving **849.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 622 ms | 146 ms | 684 ms | `ccache`: 145 ms · `sccache`: 164 ms | **174 ms** (3.9x) | **2.7 ms** (254x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 192 ms | 69 ms | 182 ms | `sccache`: 186 ms | **68 ms** (2.7x) | **3.7 ms** (50x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4465 ms | 4371 ms | 4465 ms | Gradle `--build-cache`: 4149 ms | — | **3.3 ms** (1349x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 584 ms | 243 ms | 377 ms | `ccache`: 140 ms · `sccache`: 162 ms | **175 ms** (2.2x) | **4.8 ms** (79x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 243 ms | 111 ms | 245 ms | `sccache`: 221 ms | **80 ms** (3.0x) | **4.7 ms** (52x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5039 ms | 4886 ms | 5039 ms | Gradle `--build-cache`: 4560 ms | — | **3.9 ms** (1282x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 537 ms | 156 ms | 541 ms | `ccache`: 159 ms · `sccache`: 172 ms | **147 ms** (3.7x) | **1.1 ms** (505x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 205 ms | 74 ms | 206 ms | `sccache`: 180 ms | **52 ms** (4.0x) | **1.9 ms** (106x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5329 ms | 5755 ms | 5329 ms | Gradle `--build-cache`: 5439 ms | — | **1.1 ms** (4716x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 137 ms | 380 ms | `ccache`: 134 ms · `sccache`: 152 ms | **126 ms** (3.0x) | **1.2 ms** (317x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 108 ms | 242 ms | `sccache`: 216 ms | **52 ms** (4.7x) | **1.7 ms** (139x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5161 ms | 4949 ms | 5161 ms | Gradle `--build-cache`: 4682 ms | — | **1.3 ms** (4001x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 581 ms | 145 ms | 607 ms | `ccache`: 249 ms · `sccache`: 256 ms | **237 ms** (2.6x) | **2.2 ms** (281x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 407 ms | 164 ms | 415 ms | `sccache`: 427 ms | **154 ms** (2.7x) | **2.4 ms** (175x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4695 ms | 5070 ms | 4695 ms | Gradle `--build-cache`: 5086 ms | — | **4.2 ms** (1115x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1257 ms | 177 ms | 1239 ms | `ccache`: 253 ms · `sccache`: 616 ms | **228 ms** (5.4x) | **4.5 ms** (275x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 362 ms | 162 ms | 355 ms | `sccache`: 435 ms | **139 ms** (2.6x) | **4.3 ms** (83x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4563 ms | 4381 ms | 4563 ms | Gradle `--build-cache`: 4245 ms | — | **7.2 ms** (630x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **182**.
