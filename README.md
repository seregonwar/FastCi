# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`06f71d8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,477** (26x) | **22,468** (18x) | **1,304** (1.8x) MB/s | 464 MB/s | 74.1 -> **9.4 us** (7.9x) | 57.3 -> **5.5 ms** (**10x**) | 1x | 20.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,570** (25x) | **7,606** (7.6x) | **736** (1.19x) MB/s | 314 MB/s | 98.6 -> **15.1 us** (6.5x) | 142.8 -> **11.6 ms** (**12x**) | 1x | 49.6 MiB |
| **Linux x64 (GCC)** | ASM | **7,858** (20x) | **40,898** (14x) | **1,378** (2.1x) MB/s | 2,023 MB/s | 47.7 -> **10.5 us** (4.6x) | 17.7 -> **2.6 ms** (**6.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,440** (47x) | **12,498** (4.2x) | **876** (1.24x) MB/s | 2,391 MB/s | 52.3 -> **8.1 us** (6.4x) | 15.9 -> **2.0 ms** (**8.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,969** (18x) | **14,706** (10x) | **1,059** (1.6x) MB/s | 603 MB/s | 110.7 -> **25.0 us** (4.4x) | 52.4 -> **11.5 ms** (**4.5x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,629** (21x) | **33,717** (15x) | **1,282** (3.1x) MB/s | 652 MB/s | 70.5 -> **21.7 us** (3.2x) | 409.4 -> **26.8 ms** (**15x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 3.9ms -> 5.5ms
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 36.2x -> 24.8x
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.9ms -> 11.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,629 MB/s**, SSE2 `find_byte` **33,717 MB/s**, statcache **70.5 -> 21.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **409.4 ms** to **26.8 ms** (**15.3x faster**, saving **765.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 602 ms | 109 ms | 359 ms | `ccache`: 110 ms · `sccache`: 122 ms | **127 ms** (2.8x) | **3.2 ms** (113x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 156 ms | 58 ms | 157 ms | `sccache`: 135 ms | **58 ms** (2.7x) | **4.6 ms** (34x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3970 ms | 4437 ms | 3970 ms | Gradle `--build-cache`: 3499 ms | — | **2.9 ms** (1388x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 401 ms | 144 ms | 385 ms | `ccache`: 138 ms · `sccache`: 161 ms | **178 ms** (2.2x) | **5.3 ms** (73x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 111 ms | 248 ms | `sccache`: 222 ms | **81 ms** (3.0x) | **5.8 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5454 ms | 5281 ms | 5454 ms | Gradle `--build-cache`: 5020 ms | — | **5.0 ms** (1084x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 518 ms | 166 ms | 519 ms | `ccache`: 166 ms · `sccache`: 191 ms | **162 ms** (3.2x) | **1.5 ms** (339x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 212 ms | 79 ms | 212 ms | `sccache`: 205 ms | **57 ms** (3.7x) | **2.3 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5294 ms | 5454 ms | 5294 ms | Gradle `--build-cache`: 5198 ms | — | **1.8 ms** (2991x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 133 ms | 350 ms | `ccache`: 142 ms · `sccache`: 143 ms | **127 ms** (2.8x) | **1.3 ms** (271x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 106 ms | 241 ms | `sccache`: 212 ms | **53 ms** (4.5x) | **1.8 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5703 ms | 5376 ms | 5703 ms | Gradle `--build-cache`: 4953 ms | — | **1.3 ms** (4321x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 874 ms | 202 ms | 875 ms | `ccache`: 365 ms · `sccache`: 284 ms | **287 ms** (3.0x) | **2.1 ms** (413x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 603 ms | 226 ms | 522 ms | `sccache`: 543 ms | **174 ms** (3.0x) | **2.6 ms** (197x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5734 ms | 6257 ms | 5734 ms | Gradle `--build-cache`: 5388 ms | — | **3.7 ms** (1554x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1512 ms | 222 ms | 1502 ms | `ccache`: 316 ms · `sccache`: 740 ms | **252 ms** (5.9x) | **6.1 ms** (247x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 416 ms | 202 ms | 407 ms | `sccache`: 542 ms | **179 ms** (2.3x) | **5.8 ms** (70x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5650 ms | 5492 ms | 5650 ms | Gradle `--build-cache`: 5470 ms | — | **9.0 ms** (628x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **212**.
