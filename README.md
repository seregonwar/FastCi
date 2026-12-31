# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`98df5df`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,052** (21x) | **20,098** (17x) | **1,317** (1.8x) MB/s | 453 MB/s | 92.3 -> **15.9 us** (5.8x) | 83.9 -> **6.5 ms** (**13x**) | 1x | 16.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,366** (24x) | **7,415** (7.6x) | **729** (1.17x) MB/s | 323 MB/s | 101.2 -> **18.6 us** (5.4x) | 134.5 -> **10.9 ms** (**12x**) | 1x | 55.4 MiB |
| **Linux x64 (GCC)** | ASM | **7,923** (21x) | **38,047** (13x) | **1,259** (2.1x) MB/s | 1,840 MB/s | 47.4 -> **9.4 us** (5.0x) | 19.7 -> **2.7 ms** (**7.3x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,885** (53x) | **16,727** (5.5x) | **1,011** (1.25x) MB/s | 3,007 MB/s | 43.0 -> **6.4 us** (6.7x) | 10.4 -> **1.2 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,018** (21x) | **14,002** (5.3x) | **971** (1.45x) MB/s | 701 MB/s | 55.3 -> **12.4 us** (4.5x) | 43.4 -> **6.3 ms** (**6.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,067** (21x) | **62,663** (16x) | **1,355** (3.1x) MB/s | 718 MB/s | 71.3 -> **18.5 us** (3.9x) | 350.5 -> **32.5 ms** (**11x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 38.4x -> 24.2x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,067 MB/s**, SSE2 `find_byte` **62,663 MB/s**, statcache **71.3 -> 18.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **350.5 ms** to **32.5 ms** (**10.8x faster**, saving **636.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 440 ms | 140 ms | 428 ms | `ccache`: 142 ms · `sccache`: 155 ms | **167 ms** (2.6x) | **3.0 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 169 ms | 65 ms | 169 ms | `sccache`: 157 ms | **66 ms** (2.6x) | **3.7 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4104 ms | 4127 ms | 4104 ms | Gradle `--build-cache`: 3876 ms | — | **3.1 ms** (1303x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 405 ms | 135 ms | 345 ms | `ccache`: 128 ms · `sccache`: 139 ms | **159 ms** (2.2x) | **4.1 ms** (85x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 236 ms | 107 ms | 232 ms | `sccache`: 205 ms | **78 ms** (3.0x) | **4.8 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4877 ms | 4785 ms | 4877 ms | Gradle `--build-cache`: 4549 ms | — | **3.6 ms** (1351x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 556 ms | 159 ms | 552 ms | `ccache`: 160 ms · `sccache`: 185 ms | **154 ms** (3.6x) | **1.4 ms** (383x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 205 ms | 77 ms | 210 ms | `sccache`: 199 ms | **59 ms** (3.6x) | **2.3 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5971 ms | 5782 ms | 5971 ms | Gradle `--build-cache`: 4885 ms | — | **1.6 ms** (3663x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 244 ms | 85 ms | 251 ms | `ccache`: 79 ms · `sccache`: 90 ms | **75 ms** (3.3x) | **0.8 ms** (317x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 150 ms | 71 ms | 158 ms | `sccache`: 139 ms | **33 ms** (4.8x) | **1.2 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2680 ms | 2615 ms | 2680 ms | Gradle `--build-cache`: 2486 ms | — | **0.8 ms** (3436x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 918 ms | 220 ms | 824 ms | `ccache`: 366 ms · `sccache`: 352 ms | **267 ms** (3.1x) | **2.8 ms** (292x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 527 ms | 227 ms | 533 ms | `sccache`: 557 ms | **209 ms** (2.5x) | **3.2 ms** (166x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6196 ms | 5819 ms | 6196 ms | Gradle `--build-cache`: 5423 ms | — | **2.9 ms** (2144x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1404 ms | 206 ms | 1406 ms | `ccache`: 267 ms · `sccache`: 696 ms | **249 ms** (5.7x) | **5.1 ms** (278x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 395 ms | 172 ms | 401 ms | `sccache`: 531 ms | **184 ms** (2.2x) | **5.1 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5561 ms | 5290 ms | 5561 ms | Gradle `--build-cache`: 5109 ms | — | **7.9 ms** (701x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **199**.
