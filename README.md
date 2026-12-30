# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`767ee84`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,939** (22x) | **16,357** (16x) | **1,052** (1.8x) MB/s | 341 MB/s | 102.5 -> **16.6 us** (6.2x) | 94.1 -> **8.5 ms** (**11x**) | 1x | 18.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,508** (39x) | **12,137** (8.4x) | **935** (1.18x) MB/s | 466 MB/s | 73.3 -> **10.9 us** (6.7x) | 86.3 -> **7.3 ms** (**12x**) | 1x | 48.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,868** (21x) | **23,317** (14x) | **882** (1.50x) MB/s | 1,836 MB/s | 46.1 -> **9.6 us** (4.8x) | 19.1 -> **2.8 ms** (**6.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,011** (48x) | **12,704** (4.0x) | **875** (1.24x) MB/s | 2,330 MB/s | 52.1 -> **8.2 us** (6.4x) | 15.2 -> **2.0 ms** (**7.6x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,242** (23x) | **16,575** (6.0x) | **1,190** (2.0x) MB/s | 1,186 MB/s | 61.6 -> **11.7 us** (5.3x) | 40.1 -> **6.6 ms** (**6.1x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,900** (21x) | **31,546** (10x) | **1,215** (2.1x) MB/s | 465 MB/s | 113.7 -> **37.9 us** (3.0x) | 503.0 -> **41.1 ms** (**12x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,900 MB/s**, SSE2 `find_byte` **31,546 MB/s**, statcache **113.7 -> 37.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **503.0 ms** to **41.1 ms** (**12.2x faster**, saving **923.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 779 ms | 155 ms | 542 ms | `ccache`: 159 ms · `sccache`: 181 ms | **190 ms** (2.9x) | **3.2 ms** (167x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 194 ms | 73 ms | 195 ms | `sccache`: 180 ms | **75 ms** (2.6x) | **4.3 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5658 ms | 5408 ms | 5658 ms | Gradle `--build-cache`: 4881 ms | — | **3.6 ms** (1567x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 264 ms | 80 ms | 233 ms | `ccache`: 76 ms · `sccache`: 84 ms | **99 ms** (2.4x) | **2.5 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 150 ms | 69 ms | 154 ms | `sccache`: 128 ms | **50 ms** (3.1x) | **3.1 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2571 ms | 2477 ms | 2571 ms | Gradle `--build-cache`: 2407 ms | — | **2.9 ms** (890x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 563 ms | 166 ms | 556 ms | `ccache`: 174 ms · `sccache`: 185 ms | **160 ms** (3.5x) | **1.5 ms** (364x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 214 ms | 79 ms | 210 ms | `sccache`: 193 ms | **57 ms** (3.7x) | **2.3 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5457 ms | 5286 ms | 5457 ms | Gradle `--build-cache`: 5053 ms | — | **1.6 ms** (3368x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 365 ms | 136 ms | 377 ms | `ccache`: 134 ms · `sccache`: 153 ms | **125 ms** (3.0x) | **1.2 ms** (314x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 107 ms | 235 ms | `sccache`: 210 ms | **50 ms** (4.7x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4954 ms | 4866 ms | 4954 ms | Gradle `--build-cache`: 4514 ms | — | **1.2 ms** (4271x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 708 ms | 206 ms | 739 ms | `ccache`: 357 ms · `sccache`: 274 ms | **246 ms** (3.0x) | **5.2 ms** (143x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 515 ms | 204 ms | 535 ms | `sccache`: 495 ms | **216 ms** (2.5x) | **3.7 ms** (145x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4928 ms | 4837 ms | 4928 ms | Gradle `--build-cache`: 4481 ms | — | **3.4 ms** (1471x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2287 ms | 280 ms | 2325 ms | `ccache`: 430 ms · `sccache`: 992 ms | **327 ms** (7.1x) | **9.2 ms** (253x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 509 ms | 234 ms | 511 ms | `sccache`: 669 ms | **217 ms** (2.3x) | **9.1 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8148 ms | 7967 ms | 8148 ms | Gradle `--build-cache`: 7428 ms | — | **15.9 ms** (512x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **172**.
