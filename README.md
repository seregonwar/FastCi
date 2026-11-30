# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`aea37c9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,051** (21x) | **20,387** (18x) | **1,304** (1.8x) MB/s | 451 MB/s | 110.8 -> **1.9 us** (59x) | 107.7 -> **7.5 ms** (**14x**) | 1x | 22.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,324** (24x) | **7,844** (8.0x) | **738** (1.18x) MB/s | 291 MB/s | 160.8 -> **1.8 us** (89x) | 154.0 -> **12.1 ms** (**13x**) | 1x | 57.1 MiB |
| **Linux x64 (GCC)** | ASM | **8,428** (21x) | **34,455** (10x) | **1,245** (1.9x) MB/s | 2,096 MB/s | 35.6 -> **0.6 us** (64x) | 18.8 -> **1.7 ms** (**11x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,730** (45x) | **12,539** (4.2x) | **875** (1.23x) MB/s | 2,254 MB/s | 45.3 -> **0.7 us** (67x) | 31.0 -> **2.3 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,329** (23x) | **13,408** (6.3x) | **1,132** (1.7x) MB/s | 1,012 MB/s | 69.6 -> **1.7 us** (42x) | 34.8 -> **5.4 ms** (**6.5x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,034** (22x) | **38,047** (13x) | **1,223** (2.1x) MB/s | 493 MB/s | 76.0 -> **4.3 us** (18x) | 382.1 -> **35.3 ms** (**11x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,034 MB/s**, SSE2 `find_byte` **38,047 MB/s**, statcache **76.0 -> 4.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **382.1 ms** to **35.3 ms** (**10.8x faster**, saving **693.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 509 ms | 141 ms | 436 ms | `ccache`: 143 ms | **160 ms** (2.7x) | **2.3 ms** (187x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 171 ms | 65 ms | 171 ms | `sccache`: n/a | **69 ms** (2.5x) | **3.6 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4093 ms | 4221 ms | 4093 ms | Gradle `--build-cache`: 3976 ms | — | **2.8 ms** (1462x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 389 ms | 143 ms | 384 ms | `ccache`: 140 ms | **168 ms** (2.3x) | **4.2 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 105 ms | 237 ms | `sccache`: n/a | **76 ms** (3.1x) | **4.1 ms** (57x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5097 ms | 5048 ms | 5097 ms | Gradle `--build-cache`: 4771 ms | — | **4.1 ms** (1249x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 521 ms | 142 ms | 558 ms | `ccache`: 139 ms | **122 ms** (4.6x) | **0.7 ms** (754x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 188 ms | 66 ms | 183 ms | `sccache`: 166 ms | **54 ms** (3.4x) | **1.9 ms** (94x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5372 ms | 5460 ms | 5372 ms | Gradle `--build-cache`: 5085 ms | — | **0.8 ms** (6320x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 414 ms | 146 ms | 383 ms | `ccache`: 192 ms | **469 ms** (0.82x) | **1.0 ms** (376x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 707 ms | 312 ms | 703 ms | `sccache`: 438 ms | **92 ms** (7.7x) | **2.0 ms** (350x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 7517 ms | 7357 ms | 7517 ms | Gradle `--build-cache`: 5555 ms | — | **1.3 ms** (5695x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 933 ms | 229 ms | 718 ms | `ccache`: 344 ms | **251 ms** (2.9x) | **2.1 ms** (342x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 619 ms | 275 ms | 533 ms | `sccache`: 559 ms | **219 ms** (2.4x) | **3.4 ms** (156x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5783 ms | 6771 ms | 5783 ms | Gradle `--build-cache`: 5752 ms | — | **20.5 ms** (282x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2262 ms | 299 ms | 2286 ms | `ccache`: 426 ms | **340 ms** (6.7x) | **11.0 ms** (208x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 529 ms | 241 ms | 515 ms | `sccache`: n/a | **210 ms** (2.4x) | **12.9 ms** (40x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8223 ms | 7917 ms | 8223 ms | Gradle `--build-cache`: 7392 ms | — | **13.8 ms** (594x) |

Total archived runs in [`history.json`](history.json): **16**.
