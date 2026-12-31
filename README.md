# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b58a66c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,629** (26x) | **23,356** (19x) | **1,320** (1.9x) MB/s | 526 MB/s | 65.8 -> **8.4 us** (7.8x) | 54.7 -> **5.5 ms** (**10.0x**) | 1x | 18.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,452** (39x) | **12,167** (8.2x) | **937** (1.18x) MB/s | 440 MB/s | 77.4 -> **12.4 us** (6.2x) | 100.0 -> **7.4 ms** (**14x**) | 1x | 54.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,868** (20x) | **62,137** (16x) | **1,388** (3.1x) MB/s | 2,492 MB/s | 45.1 -> **8.4 us** (5.4x) | 14.5 -> **2.1 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,365** (47x) | **12,685** (4.1x) | **869** (1.23x) MB/s | 2,277 MB/s | 52.6 -> **8.4 us** (6.3x) | 20.4 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,371** (22x) | **16,064** (6.1x) | **1,179** (1.7x) MB/s | 1,169 MB/s | 86.2 -> **12.6 us** (6.8x) | 42.0 -> **6.1 ms** (**6.8x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,561** (19x) | **40,472** (15x) | **1,066** (1.9x) MB/s | 465 MB/s | 94.7 -> **22.9 us** (4.1x) | 511.5 -> **33.0 ms** (**16x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,561 MB/s**, SSE2 `find_byte` **40,472 MB/s**, statcache **94.7 -> 22.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **511.5 ms** to **33.0 ms** (**15.5x faster**, saving **957.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 614 ms | 91 ms | 337 ms | `ccache`: 98 ms · `sccache`: 111 ms | **112 ms** (3.0x) | **2.2 ms** (156x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 47 ms | 130 ms | `sccache`: 110 ms | **46 ms** (2.8x) | **3.2 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4020 ms | 3483 ms | 4020 ms | Gradle `--build-cache`: 3699 ms | — | **2.3 ms** (1733x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 699 ms | 296 ms | 945 ms | `ccache`: 83 ms · `sccache`: 94 ms | **106 ms** (8.9x) | **2.7 ms** (349x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 162 ms | 75 ms | 163 ms | `sccache`: 146 ms | **54 ms** (3.0x) | **3.4 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2832 ms | 2770 ms | 2832 ms | Gradle `--build-cache`: 2543 ms | — | **3.4 ms** (826x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 394 ms | 135 ms | 439 ms | `ccache`: 138 ms · `sccache`: 153 ms | **128 ms** (3.4x) | **1.3 ms** (345x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 173 ms | 166 ms | 173 ms | `sccache`: 170 ms | **50 ms** (3.5x) | **2.0 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4108 ms | 4112 ms | 4108 ms | Gradle `--build-cache`: 3515 ms | — | **1.4 ms** (2853x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 383 ms | 146 ms | 571 ms | `ccache`: 141 ms · `sccache`: 161 ms | **137 ms** (4.2x) | **1.3 ms** (433x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 245 ms | 107 ms | 244 ms | `sccache`: 221 ms | **52 ms** (4.7x) | **1.7 ms** (141x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5377 ms | 5234 ms | 5377 ms | Gradle `--build-cache`: 4942 ms | — | **1.3 ms** (4201x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 894 ms | 170 ms | 831 ms | `ccache`: 361 ms · `sccache`: 406 ms | **252 ms** (3.3x) | **3.0 ms** (278x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 596 ms | 216 ms | 557 ms | `sccache`: 423 ms | **139 ms** (4.0x) | **2.3 ms** (245x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4778 ms | 8069 ms | 4778 ms | Gradle `--build-cache`: 6912 ms | — | **10.3 ms** (463x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2068 ms | 269 ms | 2047 ms | `ccache`: 491 ms · `sccache`: 896 ms | **311 ms** (6.6x) | **6.8 ms** (300x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 522 ms | 233 ms | 515 ms | `sccache`: 640 ms | **213 ms** (2.4x) | **6.7 ms** (77x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7805 ms | 7716 ms | 7805 ms | Gradle `--build-cache`: 7063 ms | — | **10.9 ms** (717x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **175**.
