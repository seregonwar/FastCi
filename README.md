# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0d420d2`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,640** (21x) | **18,466** (16x) | **1,284** (1.8x) MB/s | 451 MB/s | 88.0 -> **15.5 us** (5.7x) | 94.6 -> **6.9 ms** (**14x**) | 1x | 18.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,265** (24x) | **7,729** (7.9x) | **734** (1.22x) MB/s | 309 MB/s | 99.7 -> **17.1 us** (5.8x) | 140.8 -> **13.7 ms** (**10x**) | 1x | 48.1 MiB |
| **Linux x64 (GCC)** | ASM | **10,258** (20x) | **63,939** (16x) | **1,443** (3.2x) MB/s | 2,593 MB/s | 42.0 -> **7.9 us** (5.3x) | 14.5 -> **1.9 ms** (**7.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,914** (50x) | **12,712** (4.0x) | **881** (1.25x) MB/s | 2,479 MB/s | 52.1 -> **8.6 us** (6.1x) | 18.8 -> **1.8 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,663** (20x) | **19,108** (6.2x) | **1,234** (1.6x) MB/s | 1,594 MB/s | 55.4 -> **11.7 us** (4.8x) | 28.6 -> **5.1 ms** (**5.6x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,531** (19x) | **31,307** (9.6x) | **1,193** (1.9x) MB/s | 460 MB/s | 95.6 -> **29.4 us** (3.3x) | 400.1 -> **38.4 ms** (**10x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 37.8x -> 23.9x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 8.5ms -> 13.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,531 MB/s**, SSE2 `find_byte` **31,307 MB/s**, statcache **95.6 -> 29.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **400.1 ms** to **38.4 ms** (**10.4x faster**, saving **723.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 666 ms | 147 ms | 454 ms | `ccache`: 153 ms · `sccache`: 172 ms | **185 ms** (2.5x) | **3.1 ms** (146x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 176 ms | 68 ms | 179 ms | `sccache`: 169 ms | **73 ms** (2.5x) | **3.6 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4544 ms | 4436 ms | 4544 ms | Gradle `--build-cache`: 4136 ms | — | **3.3 ms** (1369x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 782 ms | 145 ms | 382 ms | `ccache`: 137 ms · `sccache`: 158 ms | **175 ms** (2.2x) | **4.4 ms** (86x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 107 ms | 243 ms | `sccache`: 215 ms | **79 ms** (3.1x) | **5.2 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5348 ms | 5180 ms | 5348 ms | Gradle `--build-cache`: 4801 ms | — | **4.0 ms** (1327x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 374 ms | 128 ms | 369 ms | `ccache`: 128 ms · `sccache`: 145 ms | **120 ms** (3.1x) | **1.2 ms** (302x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 168 ms | 63 ms | 163 ms | `sccache`: 153 ms | **46 ms** (3.6x) | **1.8 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3744 ms | 4064 ms | 3744 ms | Gradle `--build-cache`: 3980 ms | — | **1.4 ms** (2713x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 460 ms | 253 ms | 363 ms | `ccache`: 132 ms · `sccache`: 153 ms | **128 ms** (2.8x) | **1.2 ms** (305x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 227 ms | 103 ms | 223 ms | `sccache`: 204 ms | **47 ms** (4.7x) | **1.8 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5064 ms | 5012 ms | 5064 ms | Gradle `--build-cache`: 4653 ms | — | **1.2 ms** (4117x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 430 ms | 147 ms | 469 ms | `ccache`: 199 ms · `sccache`: 205 ms | **206 ms** (2.3x) | **3.1 ms** (152x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 386 ms | 160 ms | 389 ms | `sccache`: 380 ms | **148 ms** (2.6x) | **2.8 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3133 ms | 3444 ms | 3133 ms | Gradle `--build-cache`: 2886 ms | — | **2.5 ms** (1268x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2155 ms | 273 ms | 2173 ms | `ccache`: 428 ms · `sccache`: 947 ms | **327 ms** (6.6x) | **8.5 ms** (256x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 530 ms | 262 ms | 576 ms | `sccache`: 678 ms | **225 ms** (2.6x) | **7.9 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8089 ms | 7745 ms | 8089 ms | Gradle `--build-cache`: 7427 ms | — | **13.7 ms** (590x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **161**.
