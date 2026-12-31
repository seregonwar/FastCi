# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`4d593b5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,570** (26x) | **23,216** (19x) | **1,302** (1.8x) MB/s | 493 MB/s | 71.7 -> **8.9 us** (8.0x) | 60.1 -> **3.7 ms** (**16x**) | 1x | 16.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,400** (25x) | **7,996** (8.1x) | **736** (1.23x) MB/s | 307 MB/s | 102.6 -> **15.3 us** (6.7x) | 145.0 -> **12.5 ms** (**12x**) | 1x | 54.9 MiB |
| **Linux x64 (GCC)** | ASM | **9,600** (21x) | **64,204** (17x) | **1,478** (2.0x) MB/s | 2,974 MB/s | 33.0 -> **4.7 us** (6.9x) | 11.2 -> **1.3 ms** (**8.6x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,716** (52x) | **16,596** (5.5x) | **1,010** (1.24x) MB/s | 2,976 MB/s | 42.8 -> **6.3 us** (6.7x) | 10.0 -> **1.1 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,304** (21x) | **15,424** (5.6x) | **1,200** (1.7x) MB/s | 1,551 MB/s | 53.8 -> **11.7 us** (4.6x) | 31.4 -> **4.9 ms** (**6.4x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,726** (19x) | **39,565** (14x) | **1,122** (1.9x) MB/s | 490 MB/s | 81.7 -> **22.4 us** (3.6x) | 388.2 -> **30.0 ms** (**13x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 38.8x -> 24.5x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 7.3ms -> 12.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,726 MB/s**, SSE2 `find_byte` **39,565 MB/s**, statcache **81.7 -> 22.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **388.2 ms** to **30.0 ms** (**13.0x faster**, saving **716.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 671 ms | 102 ms | 345 ms | `ccache`: 103 ms · `sccache`: 112 ms | **118 ms** (2.9x) | **2.4 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 143 ms | 50 ms | 134 ms | `sccache`: 125 ms | **54 ms** (2.5x) | **3.4 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4237 ms | 4102 ms | 4237 ms | Gradle `--build-cache`: 3950 ms | — | **1.9 ms** (2230x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 407 ms | 138 ms | 386 ms | `ccache`: 134 ms · `sccache`: 153 ms | **168 ms** (2.3x) | **4.3 ms** (89x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 246 ms | 110 ms | 240 ms | `sccache`: 219 ms | **79 ms** (3.0x) | **4.5 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4946 ms | 4740 ms | 4946 ms | Gradle `--build-cache`: 4379 ms | — | **4.7 ms** (1055x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 337 ms | 92 ms | 343 ms | `ccache`: 93 ms · `sccache`: 107 ms | **85 ms** (4.0x) | **0.8 ms** (424x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 49 ms | 132 ms | `sccache`: 122 ms | **38 ms** (3.5x) | **1.6 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3867 ms | 3987 ms | 3867 ms | Gradle `--build-cache`: 3673 ms | — | **0.8 ms** (5023x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 240 ms | 84 ms | 242 ms | `ccache`: 79 ms · `sccache`: 93 ms | **75 ms** (3.2x) | **0.9 ms** (282x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 157 ms | 72 ms | 153 ms | `sccache`: 135 ms | **33 ms** (4.6x) | **1.3 ms** (120x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2643 ms | 2586 ms | 2643 ms | Gradle `--build-cache`: 2389 ms | — | **0.8 ms** (3345x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 646 ms | 156 ms | 638 ms | `ccache`: 319 ms · `sccache`: 221 ms | **209 ms** (3.1x) | **2.1 ms** (301x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 449 ms | 150 ms | 400 ms | `sccache`: 466 ms | **159 ms** (2.5x) | **2.9 ms** (140x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4972 ms | 3702 ms | 4972 ms | Gradle `--build-cache`: 3579 ms | — | **2.8 ms** (1782x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1972 ms | 263 ms | 2054 ms | `ccache`: 348 ms · `sccache`: 862 ms | **296 ms** (6.9x) | **6.7 ms** (308x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 500 ms | 218 ms | 500 ms | `sccache`: 624 ms | **199 ms** (2.5x) | **6.5 ms** (76x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7559 ms | 7307 ms | 7559 ms | Gradle `--build-cache`: 6964 ms | — | **10.7 ms** (704x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **173**.
