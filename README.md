# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`794c43b`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,840** (20x) | **20,324** (17x) | **1,314** (1.8x) MB/s | 438 MB/s | 83.9 -> **17.3 us** (4.9x) | 91.9 -> **7.2 ms** (**13x**) | 1x | 23.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,386** (24x) | **7,720** (7.9x) | **739** (1.20x) MB/s | 306 MB/s | 105.6 -> **16.4 us** (6.5x) | 145.6 -> **13.2 ms** (**11x**) | 1x | 65.1 MiB |
| **Linux x64 (GCC)** | ASM | **7,799** (21x) | **43,101** (14x) | **1,128** (1.9x) MB/s | 2,180 MB/s | 42.1 -> **6.0 us** (7.1x) | 17.2 -> **1.8 ms** (**9.5x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **23,176** (53x) | **16,700** (5.5x) | **1,010** (1.26x) MB/s | 3,054 MB/s | 43.0 -> **6.4 us** (6.7x) | 9.6 -> **1.2 ms** (**8.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,441** (20x) | **6,192** (2.9x) | **845** (1.46x) MB/s | 838 MB/s | 88.7 -> **35.8 us** (2.5x) | 49.8 -> **8.1 ms** (**6.1x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,918** (21x) | **32,267** (11x) | **1,190** (2.2x) MB/s | 472 MB/s | 110.1 -> **34.4 us** (3.2x) | 442.5 -> **43.3 ms** (**10x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.7ms -> 8.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,918 MB/s**, SSE2 `find_byte` **32,267 MB/s**, statcache **110.1 -> 34.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **442.5 ms** to **43.3 ms** (**10.2x faster**, saving **798.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 477 ms | 152 ms | 467 ms | `ccache`: 156 ms · `sccache`: 179 ms | **184 ms** (2.5x) | **3.9 ms** (120x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 186 ms | 70 ms | 192 ms | `sccache`: 180 ms | **77 ms** (2.5x) | **4.8 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4716 ms | 4848 ms | 4716 ms | Gradle `--build-cache`: 4219 ms | — | **3.6 ms** (1310x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 135 ms | 371 ms | `ccache`: 134 ms · `sccache`: 152 ms | **169 ms** (2.2x) | **5.3 ms** (69x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 104 ms | 234 ms | `sccache`: 208 ms | **76 ms** (3.1x) | **5.4 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5122 ms | 5017 ms | 5122 ms | Gradle `--build-cache`: 4581 ms | — | **4.1 ms** (1262x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 472 ms | 127 ms | 461 ms | `ccache`: 131 ms · `sccache`: 145 ms | **119 ms** (3.9x) | **1.1 ms** (408x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 189 ms | 66 ms | 178 ms | `sccache`: 159 ms | **48 ms** (3.7x) | **2.1 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5234 ms | 4875 ms | 5234 ms | Gradle `--build-cache`: 4716 ms | — | **1.1 ms** (4716x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 230 ms | 77 ms | 233 ms | `ccache`: 73 ms · `sccache`: 86 ms | **68 ms** (3.4x) | **0.8 ms** (277x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 146 ms | 65 ms | 140 ms | `sccache`: 123 ms | **30 ms** (4.7x) | **1.2 ms** (115x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2481 ms | 2412 ms | 2481 ms | Gradle `--build-cache`: 2256 ms | — | **0.8 ms** (3063x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 901 ms | 251 ms | 858 ms | `ccache`: 446 ms · `sccache`: 335 ms | **297 ms** (2.9x) | **3.1 ms** (280x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 621 ms | 216 ms | 663 ms | `sccache`: 614 ms | **505 ms** (1.31x) | **3.2 ms** (206x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9441 ms | 5886 ms | 9441 ms | Gradle `--build-cache`: 5698 ms | — | **4.3 ms** (2185x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2275 ms | 287 ms | 2267 ms | `ccache`: 935 ms · `sccache`: 1080 ms | **1109 ms** (2.0x) | **19.4 ms** (117x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 534 ms | 242 ms | 535 ms | `sccache`: 678 ms | **233 ms** (2.3x) | **9.4 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7891 ms | 7922 ms | 7891 ms | Gradle `--build-cache`: 7318 ms | — | **15.7 ms** (502x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **204**.
