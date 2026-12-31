# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b46ca77`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,495** (26x) | **23,352** (19x) | **1,316** (1.9x) MB/s | 489 MB/s | 70.6 -> **8.9 us** (7.9x) | 57.4 -> **4.9 ms** (**12x**) | 1x | 19.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,466** (25x) | **7,503** (7.6x) | **735** (1.23x) MB/s | 314 MB/s | 104.6 -> **16.7 us** (6.3x) | 131.9 -> **10.9 ms** (**12x**) | 1x | 43.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,847** (20x) | **40,236** (14x) | **1,271** (2.1x) MB/s | 1,769 MB/s | 48.7 -> **9.5 us** (5.1x) | 20.2 -> **2.7 ms** (**7.4x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,016** (48x) | **12,724** (4.1x) | **876** (1.24x) MB/s | 2,419 MB/s | 53.4 -> **8.1 us** (6.6x) | 19.3 -> **2.1 ms** (**9.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,055** (22x) | **15,000** (6.5x) | **994** (1.7x) MB/s | 1,381 MB/s | 59.8 -> **12.5 us** (4.8x) | 29.9 -> **4.8 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,368** (18x) | **41,973** (15x) | **1,092** (2.0x) MB/s | 445 MB/s | 89.1 -> **22.5 us** (4.0x) | 575.0 -> **33.0 ms** (**17x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,368 MB/s**, SSE2 `find_byte` **41,973 MB/s**, statcache **89.1 -> 22.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **575.0 ms** to **33.0 ms** (**17.4x faster**, saving **1084.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 503 ms | 107 ms | 351 ms | `ccache`: 105 ms · `sccache`: 117 ms | **121 ms** (2.9x) | **2.2 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 54 ms | 149 ms | `sccache`: 130 ms | **56 ms** (2.7x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4096 ms | 3883 ms | 4096 ms | Gradle `--build-cache`: 3858 ms | — | **2.3 ms** (1773x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 1215 ms | 129 ms | 351 ms | `ccache`: 126 ms · `sccache`: 139 ms | **163 ms** (2.2x) | **3.9 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 219 ms | 98 ms | 221 ms | `sccache`: 190 ms | **68 ms** (3.2x) | **4.3 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4819 ms | 4681 ms | 4819 ms | Gradle `--build-cache`: 4355 ms | — | **5.2 ms** (925x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 578 ms | 176 ms | 571 ms | `ccache`: 174 ms · `sccache`: 198 ms | **162 ms** (3.5x) | **1.7 ms** (328x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 228 ms | 87 ms | 223 ms | `sccache`: 219 ms | **65 ms** (3.4x) | **2.5 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 6279 ms | 6172 ms | 6279 ms | Gradle `--build-cache`: 5655 ms | — | **1.8 ms** (3547x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 401 ms | 142 ms | 392 ms | `ccache`: 141 ms · `sccache`: 160 ms | **134 ms** (2.9x) | **1.2 ms** (319x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 243 ms | 105 ms | 243 ms | `sccache`: 224 ms | **52 ms** (4.7x) | **1.8 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5045 ms | 4880 ms | 5045 ms | Gradle `--build-cache`: 4776 ms | — | **1.2 ms** (4135x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 576 ms | 159 ms | 972 ms | `ccache`: 254 ms · `sccache`: 348 ms | **244 ms** (4.0x) | **2.5 ms** (395x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 433 ms | 170 ms | 653 ms | `sccache`: 425 ms | **204 ms** (3.2x) | **3.1 ms** (211x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4444 ms | 3214 ms | 4444 ms | Gradle `--build-cache`: 3551 ms | — | **2.9 ms** (1522x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2074 ms | 272 ms | 2077 ms | `ccache`: 368 ms · `sccache`: 988 ms | **308 ms** (6.7x) | **6.7 ms** (311x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 528 ms | 236 ms | 525 ms | `sccache`: 658 ms | **225 ms** (2.3x) | **7.2 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8325 ms | 7976 ms | 8325 ms | Gradle `--build-cache`: 7257 ms | — | **10.2 ms** (819x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **197**.
