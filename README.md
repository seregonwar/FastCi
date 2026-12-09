# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`bb90bb7`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,003** (21x) | **20,253** (17x) | **1,318** (1.8x) MB/s | 445 MB/s | 87.2 -> **15.4 us** (5.7x) | 84.5 -> **7.2 ms** (**12x**) | 1x | 18.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,290** (24x) | **7,996** (8.2x) | **736** (1.24x) MB/s | 308 MB/s | 96.7 -> **17.2 us** (5.6x) | 145.8 -> **11.3 ms** (**13x**) | 1x | 51.0 MiB |
| **Linux x64 (GCC)** | ASM | **9,583** (21x) | **64,190** (17x) | **1,477** (2.0x) MB/s | 2,685 MB/s | 33.9 -> **4.7 us** (7.2x) | 10.4 -> **1.3 ms** (**8.1x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **23,276** (54x) | **16,778** (5.5x) | **1,011** (1.25x) MB/s | 3,022 MB/s | 42.4 -> **6.3 us** (6.7x) | 9.5 -> **1.2 ms** (**8.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,299** (22x) | **14,440** (5.8x) | **1,194** (1.6x) MB/s | 988 MB/s | 79.0 -> **13.3 us** (6.0x) | 31.4 -> **4.5 ms** (**6.9x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,972** (21x) | **37,915** (13x) | **1,211** (2.1x) MB/s | 464 MB/s | 109.7 -> **36.5 us** (3.0x) | 403.9 -> **44.5 ms** (**9.1x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.2x -> 20.6x
- Linux x64 (Fil-C): 12-job warm DAG shifted 3.9ms -> 7.2ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.8ms -> 44.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,972 MB/s**, SSE2 `find_byte` **37,915 MB/s**, statcache **109.7 -> 36.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **403.9 ms** to **44.5 ms** (**9.1x faster**, saving **718.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 582 ms | 147 ms | 474 ms | `ccache`: 148 ms · `sccache`: 164 ms | **176 ms** (2.7x) | **2.8 ms** (172x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 174 ms | 69 ms | 181 ms | `sccache`: 171 ms | **95 ms** (1.9x) | **3.7 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4672 ms | 4563 ms | 4672 ms | Gradle `--build-cache`: 4091 ms | — | **3.3 ms** (1416x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 576 ms | 138 ms | 368 ms | `ccache`: 130 ms · `sccache`: 152 ms | **170 ms** (2.2x) | **4.3 ms** (85x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 107 ms | 235 ms | `sccache`: 201 ms | **75 ms** (3.1x) | **4.4 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5006 ms | 4878 ms | 5006 ms | Gradle `--build-cache`: 4519 ms | — | **3.6 ms** (1383x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 96 ms | 344 ms | `ccache`: 93 ms · `sccache`: 111 ms | **90 ms** (3.8x) | **0.8 ms** (419x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 141 ms | 48 ms | 135 ms | `sccache`: 113 ms | **34 ms** (3.9x) | **1.5 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3575 ms | 3862 ms | 3575 ms | Gradle `--build-cache`: 3701 ms | — | **0.8 ms** (4584x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 236 ms | 79 ms | 234 ms | `ccache`: 77 ms · `sccache`: 86 ms | **69 ms** (3.4x) | **0.8 ms** (282x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 144 ms | 67 ms | 141 ms | `sccache`: 127 ms | **30 ms** (4.7x) | **1.2 ms** (115x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2526 ms | 2470 ms | 2526 ms | Gradle `--build-cache`: 2235 ms | — | **0.8 ms** (3198x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 560 ms | 139 ms | 590 ms | `ccache`: 252 ms · `sccache`: 225 ms | **300 ms** (2.0x) | **2.3 ms** (261x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 560 ms | 234 ms | 664 ms | `sccache`: 521 ms | **239 ms** (2.8x) | **4.4 ms** (151x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7737 ms | 9850 ms | 7737 ms | Gradle `--build-cache`: 5325 ms | — | **4.9 ms** (1579x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2263 ms | 313 ms | 2307 ms | `ccache`: 403 ms · `sccache`: 971 ms | **339 ms** (6.8x) | **9.1 ms** (253x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 531 ms | 247 ms | 509 ms | `sccache`: 704 ms | **213 ms** (2.4x) | **12.4 ms** (41x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8202 ms | 7996 ms | 8202 ms | Gradle `--build-cache`: 7984 ms | — | **30.1 ms** (272x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **159**.
