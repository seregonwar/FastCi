# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`6cc7254`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,444** (26x) | **23,283** (19x) | **1,294** (1.8x) MB/s | 479 MB/s | 73.8 -> **9.7 us** (7.6x) | 64.3 -> **5.4 ms** (**12x**) | 1x | 19.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,460** (24x) | **7,904** (8.0x) | **738** (1.18x) MB/s | 284 MB/s | 113.6 -> **18.4 us** (6.2x) | 152.7 -> **17.5 ms** (**8.7x**) | 1x | 68.0 MiB |
| **Linux x64 (GCC)** | ASM | **8,917** (20x) | **46,762** (13x) | **1,534** (2.1x) MB/s | 2,352 MB/s | 40.9 -> **8.9 us** (4.6x) | 16.7 -> **2.3 ms** (**7.3x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,428** (47x) | **12,571** (4.2x) | **876** (1.24x) MB/s | 2,375 MB/s | 52.3 -> **8.2 us** (6.3x) | 17.5 -> **2.1 ms** (**8.4x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,233** (23x) | **15,075** (5.8x) | **1,055** (1.7x) MB/s | 913 MB/s | 55.3 -> **12.6 us** (4.4x) | 31.0 -> **4.5 ms** (**7.0x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,150** (18x) | **48,251** (13x) | **1,371** (1.9x) MB/s | 580 MB/s | 65.7 -> **16.2 us** (4.1x) | 393.2 -> **35.3 ms** (**11x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,150 MB/s**, SSE2 `find_byte` **48,251 MB/s**, statcache **65.7 -> 16.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **393.2 ms** to **35.3 ms** (**11.1x faster**, saving **715.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 605 ms | 108 ms | 357 ms | `ccache`: 110 ms · `sccache`: 126 ms | **126 ms** (2.8x) | **3.0 ms** (119x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 150 ms | 52 ms | 142 ms | `sccache`: 132 ms | **54 ms** (2.6x) | **4.6 ms** (31x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4165 ms | 3984 ms | 4165 ms | Gradle `--build-cache`: 3677 ms | — | **2.9 ms** (1426x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 538 ms | 148 ms | 406 ms | `ccache`: 143 ms · `sccache`: 166 ms | **189 ms** (2.1x) | **5.0 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 266 ms | 118 ms | 263 ms | `sccache`: 243 ms | **86 ms** (3.0x) | **6.1 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5733 ms | 5567 ms | 5733 ms | Gradle `--build-cache`: 5128 ms | — | **4.7 ms** (1230x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 432 ms | 141 ms | 430 ms | `ccache`: 144 ms · `sccache`: 162 ms | **137 ms** (3.1x) | **1.4 ms** (310x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 174 ms | 84 ms | 174 ms | `sccache`: 166 ms | **48 ms** (3.6x) | **2.2 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4445 ms | 4472 ms | 4445 ms | Gradle `--build-cache`: 4023 ms | — | **1.5 ms** (3044x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 138 ms | 376 ms | `ccache`: 135 ms · `sccache`: 148 ms | **126 ms** (3.0x) | **1.2 ms** (308x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 105 ms | 230 ms | `sccache`: 214 ms | **51 ms** (4.5x) | **1.7 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5164 ms | 5080 ms | 5164 ms | Gradle `--build-cache`: 4650 ms | — | **1.2 ms** (4376x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 594 ms | 141 ms | 594 ms | `ccache`: 267 ms · `sccache`: 239 ms | **204 ms** (2.9x) | **1.9 ms** (309x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 477 ms | 155 ms | 431 ms | `sccache`: 434 ms | **157 ms** (2.7x) | **2.4 ms** (180x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4536 ms | 4106 ms | 4536 ms | Gradle `--build-cache`: 4496 ms | — | **4.6 ms** (990x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1576 ms | 282 ms | 1579 ms | `ccache`: 388 ms · `sccache`: 778 ms | **261 ms** (6.1x) | **5.4 ms** (291x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 443 ms | 206 ms | 434 ms | `sccache`: 548 ms | **180 ms** (2.4x) | **5.5 ms** (79x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6743 ms | 6629 ms | 6743 ms | Gradle `--build-cache`: 6316 ms | — | **9.4 ms** (713x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **208**.
