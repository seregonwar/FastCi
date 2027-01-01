# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`df5d624`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,464** (23x) | **16,591** (15x) | **1,056** (1.7x) MB/s | 383 MB/s | 100.9 -> **13.3 us** (7.6x) | 85.4 -> **5.9 ms** (**14x**) | 1x | 16.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,224** (38x) | **12,061** (8.3x) | **938** (1.18x) MB/s | 455 MB/s | 77.9 -> **12.0 us** (6.5x) | 97.3 -> **9.3 ms** (**10x**) | 1x | 58.4 MiB |
| **Linux x64 (GCC)** | ASM | **6,952** (21x) | **36,028** (13x) | **1,181** (2.1x) MB/s | 1,793 MB/s | 53.2 -> **11.5 us** (4.6x) | 19.0 -> **2.9 ms** (**6.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,249** (47x) | **12,547** (4.0x) | **877** (1.24x) MB/s | 2,212 MB/s | 52.7 -> **8.3 us** (6.4x) | 21.8 -> **2.3 ms** (**9.6x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,491** (22x) | **16,484** (5.8x) | **1,220** (1.7x) MB/s | 1,473 MB/s | 53.3 -> **11.6 us** (4.6x) | 31.4 -> **4.7 ms** (**6.7x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,899** (20x) | **46,765** (13x) | **1,462** (2.0x) MB/s | 574 MB/s | 74.7 -> **22.1 us** (3.4x) | 395.0 -> **29.7 ms** (**13x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 3.7ms -> 5.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,899 MB/s**, SSE2 `find_byte` **46,765 MB/s**, statcache **74.7 -> 22.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **395.0 ms** to **29.7 ms** (**13.3x faster**, saving **730.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 579 ms | 142 ms | 517 ms | `ccache`: 138 ms · `sccache`: 157 ms | **154 ms** (3.4x) | **4.3 ms** (121x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 191 ms | 66 ms | 184 ms | `sccache`: 161 ms | **70 ms** (2.6x) | **5.3 ms** (34x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5681 ms | 5027 ms | 5681 ms | Gradle `--build-cache`: 5299 ms | — | **3.5 ms** (1628x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 382 ms | 86 ms | 264 ms | `ccache`: 81 ms · `sccache`: 91 ms | **100 ms** (2.6x) | **3.1 ms** (86x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 145 ms | 67 ms | 142 ms | `sccache`: 128 ms | **50 ms** (2.9x) | **3.8 ms** (37x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2490 ms | 2479 ms | 2490 ms | Gradle `--build-cache`: 2374 ms | — | **3.4 ms** (732x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 549 ms | 180 ms | 551 ms | `ccache`: 180 ms · `sccache`: 202 ms | **151 ms** (3.6x) | **1.7 ms** (319x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 245 ms | 90 ms | 245 ms | `sccache`: 201 ms | **60 ms** (4.1x) | **2.5 ms** (98x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5389 ms | 6042 ms | 5389 ms | Gradle `--build-cache`: 5229 ms | — | **1.9 ms** (2778x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 141 ms | 381 ms | `ccache`: 136 ms · `sccache`: 160 ms | **114 ms** (3.3x) | **1.3 ms** (289x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 106 ms | 238 ms | `sccache`: 214 ms | **51 ms** (4.7x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5276 ms | 5168 ms | 5276 ms | Gradle `--build-cache`: 4855 ms | — | **1.3 ms** (4028x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 567 ms | 138 ms | 578 ms | `ccache`: 301 ms · `sccache`: 200 ms | **144 ms** (4.0x) | **1.9 ms** (306x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 348 ms | 134 ms | 354 ms | `sccache`: 332 ms | **138 ms** (2.6x) | **2.1 ms** (167x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3220 ms | 3091 ms | 3220 ms | Gradle `--build-cache`: 3177 ms | — | **2.9 ms** (1095x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1517 ms | 199 ms | 1513 ms | `ccache`: 265 ms · `sccache`: 686 ms | **254 ms** (6.0x) | **3.7 ms** (406x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 376 ms | 166 ms | 375 ms | `sccache`: 471 ms | **144 ms** (2.6x) | **3.4 ms** (111x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5884 ms | 5743 ms | 5884 ms | Gradle `--build-cache`: 5459 ms | — | **4.8 ms** (1228x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **224**.
