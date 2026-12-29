# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2210292`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,983** (21x) | **18,685** (16x) | **1,323** (1.8x) MB/s | 446 MB/s | 84.0 -> **16.2 us** (5.2x) | 96.7 -> **7.0 ms** (**14x**) | 1x | 17.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,400** (24x) | **7,504** (7.5x) | **734** (1.20x) MB/s | 307 MB/s | 100.4 -> **20.8 us** (4.8x) | 146.6 -> **10.9 ms** (**14x**) | 1x | 41.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,356** (21x) | **64,190** (18x) | **1,477** (2.0x) MB/s | 2,598 MB/s | 33.8 -> **4.7 us** (7.2x) | 10.8 -> **1.3 ms** (**8.2x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,046** (46x) | **12,422** (4.0x) | **872** (1.24x) MB/s | 2,470 MB/s | 51.7 -> **8.2 us** (6.3x) | 14.1 -> **1.8 ms** (**7.7x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,126** (25x) | **15,544** (6.2x) | **1,295** (1.9x) MB/s | 804 MB/s | 56.2 -> **14.0 us** (4.0x) | 33.8 -> **6.2 ms** (**5.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,187** (22x) | **45,334** (13x) | **1,464** (2.0x) MB/s | 611 MB/s | 78.7 -> **22.2 us** (3.5x) | 437.6 -> **28.3 ms** (**15x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.9x -> 20.6x
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 6.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,187 MB/s**, SSE2 `find_byte` **45,334 MB/s**, statcache **78.7 -> 22.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **437.6 ms** to **28.3 ms** (**15.5x faster**, saving **818.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 528 ms | 146 ms | 447 ms | `ccache`: 141 ms · `sccache`: 160 ms | **175 ms** (2.6x) | **3.4 ms** (131x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 173 ms | 66 ms | 171 ms | `sccache`: 171 ms | **71 ms** (2.4x) | **3.8 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4634 ms | 4354 ms | 4634 ms | Gradle `--build-cache`: 3863 ms | — | **3.1 ms** (1471x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 424 ms | 145 ms | 373 ms | `ccache`: 140 ms · `sccache`: 155 ms | **173 ms** (2.2x) | **4.6 ms** (80x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 244 ms | 109 ms | 247 ms | `sccache`: 218 ms | **77 ms** (3.2x) | **5.5 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5122 ms | 4986 ms | 5122 ms | Gradle `--build-cache`: 4673 ms | — | **4.1 ms** (1255x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 356 ms | 104 ms | 347 ms | `ccache`: 109 ms · `sccache`: 119 ms | **100 ms** (3.5x) | **0.8 ms** (418x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 145 ms | 51 ms | 140 ms | `sccache`: 126 ms | **38 ms** (3.7x) | **1.6 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4122 ms | 3943 ms | 4122 ms | Gradle `--build-cache`: 3758 ms | — | **0.8 ms** (5217x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 128 ms | 356 ms | `ccache`: 126 ms · `sccache`: 144 ms | **120 ms** (3.0x) | **1.1 ms** (324x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 218 ms | 100 ms | 218 ms | `sccache`: 184 ms | **42 ms** (5.2x) | **1.6 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4872 ms | 4826 ms | 4872 ms | Gradle `--build-cache`: 4486 ms | — | **1.1 ms** (4274x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 661 ms | 202 ms | 697 ms | `ccache`: 330 ms · `sccache`: 224 ms | **291 ms** (2.4x) | **4.1 ms** (170x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 525 ms | 254 ms | 535 ms | `sccache`: 412 ms | **197 ms** (2.7x) | **3.5 ms** (151x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5052 ms | 5382 ms | 5052 ms | Gradle `--build-cache`: 5578 ms | — | **2.6 ms** (1921x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1770 ms | 229 ms | 1916 ms | `ccache`: 368 ms · `sccache`: 805 ms | **384 ms** (5.0x) | **6.9 ms** (276x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 436 ms | 199 ms | 463 ms | `sccache`: 604 ms | **188 ms** (2.5x) | **6.3 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6261 ms | 5915 ms | 6261 ms | Gradle `--build-cache`: 5733 ms | — | **10.6 ms** (593x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **169**.
