# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`62b4a38`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,508** (23x) | **17,077** (16x) | **1,048** (1.7x) MB/s | 405 MB/s | 91.7 -> **12.7 us** (7.2x) | 75.3 -> **5.0 ms** (**15x**) | 1x | 16.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,358** (24x) | **7,496** (7.7x) | **733** (1.23x) MB/s | 294 MB/s | 98.3 -> **17.8 us** (5.5x) | 132.3 -> **10.5 ms** (**13x**) | 1x | 46.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,387** (21x) | **64,181** (18x) | **1,468** (2.0x) MB/s | 2,646 MB/s | 33.5 -> **4.7 us** (7.1x) | 10.7 -> **1.4 ms** (**7.8x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,498** (45x) | **12,491** (4.0x) | **873** (1.24x) MB/s | 2,140 MB/s | 52.3 -> **8.4 us** (6.2x) | 19.0 -> **2.1 ms** (**9.1x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,934** (19x) | **16,349** (7.4x) | **539** (0.73x) MB/s | 1,047 MB/s | 100.8 -> **35.5 us** (2.8x) | 42.3 -> **9.4 ms** (**4.5x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,985** (21x) | **39,383** (11x) | **1,341** (1.8x) MB/s | 549 MB/s | 82.2 -> **23.3 us** (3.5x) | 415.8 -> **31.6 ms** (**13x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,985 MB/s**, SSE2 `find_byte` **39,383 MB/s**, statcache **82.2 -> 23.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **415.8 ms** to **31.6 ms** (**13.2x faster**, saving **768.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 734 ms | 138 ms | 508 ms | `ccache`: 136 ms · `sccache`: 154 ms | **162 ms** (3.1x) | **3.1 ms** (165x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 184 ms | 65 ms | 184 ms | `sccache`: 166 ms | **68 ms** (2.7x) | **4.2 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5190 ms | 5349 ms | 5190 ms | Gradle `--build-cache`: 4658 ms | — | **2.6 ms** (1996x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 371 ms | 139 ms | 374 ms | `ccache`: 138 ms · `sccache`: 149 ms | **169 ms** (2.2x) | **5.0 ms** (76x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 105 ms | 229 ms | `sccache`: 207 ms | **78 ms** (2.9x) | **4.5 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5060 ms | 4869 ms | 5060 ms | Gradle `--build-cache`: 4623 ms | — | **4.2 ms** (1216x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 353 ms | 107 ms | 349 ms | `ccache`: 105 ms · `sccache`: 118 ms | **103 ms** (3.4x) | **0.9 ms** (402x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 150 ms | 54 ms | 145 ms | `sccache`: 128 ms | **38 ms** (3.8x) | **1.6 ms** (91x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4190 ms | 4120 ms | 4190 ms | Gradle `--build-cache`: 3698 ms | — | **0.9 ms** (4816x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 415 ms | 188 ms | 388 ms | `ccache`: 135 ms · `sccache`: 164 ms | **134 ms** (2.9x) | **1.2 ms** (321x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 253 ms | 112 ms | 252 ms | `sccache`: 234 ms | **54 ms** (4.6x) | **1.8 ms** (140x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5401 ms | 5389 ms | 5401 ms | Gradle `--build-cache`: 4847 ms | — | **1.3 ms** (4061x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 915 ms | 196 ms | 888 ms | `ccache`: 376 ms · `sccache`: 323 ms | **261 ms** (3.4x) | **2.3 ms** (388x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 529 ms | 220 ms | 527 ms | `sccache`: 484 ms | **170 ms** (3.1x) | **3.3 ms** (158x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5761 ms | 5522 ms | 5761 ms | Gradle `--build-cache`: 5008 ms | — | **3.0 ms** (1933x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1685 ms | 236 ms | 1710 ms | `ccache`: 330 ms · `sccache`: 804 ms | **281 ms** (6.1x) | **6.6 ms** (261x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 444 ms | 196 ms | 438 ms | `sccache`: 582 ms | **190 ms** (2.3x) | **6.7 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6351 ms | 6282 ms | 6351 ms | Gradle `--build-cache`: 5847 ms | — | **11.0 ms** (576x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **164**.
