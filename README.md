# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`449bf4a`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,549** (26x) | **14,588** (15x) | **1,052** (1.9x) MB/s | 342 MB/s | 155.0 -> **17.2 us** (9.0x) | 112.5 -> **9.7 ms** (**12x**) | 1x | 22.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,622** (25x) | **8,102** (8.0x) | **740** (1.20x) MB/s | 370 MB/s | 158.2 -> **15.0 us** (11x) | 148.8 -> **13.2 ms** (**11x**) | 1x | 59.2 MiB |
| **Linux x64 (GCC)** | ASM | **9,438** (21x) | **64,199** (18x) | **1,470** (2.0x) MB/s | 2,663 MB/s | 32.7 -> **4.3 us** (7.7x) | 16.6 -> **1.4 ms** (**12x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,326** (47x) | **12,673** (4.1x) | **874** (1.23x) MB/s | 2,240 MB/s | 50.3 -> **6.0 us** (8.3x) | 27.0 -> **2.2 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,393** (21x) | **15,936** (6.2x) | **1,135** (1.7x) MB/s | 1,454 MB/s | 59.7 -> **11.5 us** (5.2x) | 27.6 -> **4.9 ms** (**5.6x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,237** (21x) | **52,129** (15x) | **1,220** (3.1x) MB/s | 604 MB/s | 89.3 -> **28.7 us** (3.1x) | 461.8 -> **25.7 ms** (**18x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 36.8x -> 21.1x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,237 MB/s**, SSE2 `find_byte` **52,129 MB/s**, statcache **89.3 -> 28.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **461.8 ms** to **25.7 ms** (**17.9x faster**, saving **872.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 525 ms | 143 ms | 505 ms | `ccache`: 138 ms · `sccache`: 159 ms | **326 ms** (1.6x) | **3.5 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 208 ms | 73 ms | 201 ms | `sccache`: 176 ms | **113 ms** (1.8x) | **4.9 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5147 ms | 5589 ms | 5147 ms | Gradle `--build-cache`: 5120 ms | — | **3.0 ms** (1704x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 917 ms | 130 ms | 353 ms | `ccache`: 125 ms · `sccache`: 142 ms | **277 ms** (1.27x) | **4.0 ms** (89x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 223 ms | 101 ms | 219 ms | `sccache`: 197 ms | **105 ms** (2.1x) | **4.7 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4683 ms | 4529 ms | 4683 ms | Gradle `--build-cache`: 4290 ms | — | **4.2 ms** (1105x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 108 ms | 347 ms | `ccache`: 144 ms · `sccache`: 114 ms | **109 ms** (3.2x) | **0.8 ms** (450x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 53 ms | 142 ms | `sccache`: 121 ms | **71 ms** (2.0x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3922 ms | 3932 ms | 3922 ms | Gradle `--build-cache`: 3410 ms | — | **0.8 ms** (4725x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 389 ms | 145 ms | 394 ms | `ccache`: 144 ms · `sccache`: 159 ms | **142 ms** (2.8x) | **1.2 ms** (340x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 238 ms | 106 ms | 238 ms | `sccache`: 220 ms | **84 ms** (2.8x) | **1.9 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5198 ms | 5038 ms | 5198 ms | Gradle `--build-cache`: 4679 ms | — | **1.4 ms** (3766x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 376 ms | 140 ms | 446 ms | `ccache`: 232 ms · `sccache`: 176 ms | **588 ms** (0.76x) | **2.8 ms** (161x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 396 ms | 173 ms | 406 ms | `sccache`: 485 ms | **287 ms** (1.42x) | **2.4 ms** (170x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2684 ms | 3085 ms | 2684 ms | Gradle `--build-cache`: 2706 ms | — | **2.8 ms** (948x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1548 ms | 260 ms | 1550 ms | `ccache`: 356 ms · `sccache`: 1122 ms | **380 ms** (4.1x) | **7.0 ms** (223x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 482 ms | 222 ms | 480 ms | `sccache`: 758 ms | **322 ms** (1.49x) | **5.9 ms** (82x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6232 ms | 6244 ms | 6232 ms | Gradle `--build-cache`: 5737 ms | — | **10.2 ms** (613x) |

_FastCi wrapper restore also caches the link step on GCC/Clang; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **105**.
