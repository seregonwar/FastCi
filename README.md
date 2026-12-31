# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`fd3698e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,854** (27x) | **14,601** (15x) | **1,061** (1.9x) MB/s | 394 MB/s | 89.9 -> **10.6 us** (8.5x) | 80.8 -> **6.7 ms** (**12x**) | 1x | 18.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,382** (24x) | **7,555** (7.4x) | **736** (1.19x) MB/s | 313 MB/s | 100.5 -> **17.5 us** (5.8x) | 137.8 -> **12.2 ms** (**11x**) | 1x | 51.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,918** (20x) | **46,411** (13x) | **1,529** (2.1x) MB/s | 2,228 MB/s | 40.6 -> **8.9 us** (4.6x) | 14.8 -> **2.1 ms** (**7.0x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,475** (45x) | **12,322** (4.2x) | **875** (1.24x) MB/s | 2,131 MB/s | 52.8 -> **8.2 us** (6.4x) | 19.5 -> **2.2 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,441** (24x) | **14,760** (7.9x) | **1,136** (1.7x) MB/s | 678 MB/s | 123.0 -> **285.5 us** (0.43x) | 41.5 -> **6.5 ms** (**6.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,168** (21x) | **43,011** (25x) | **1,446** (2.0x) MB/s | 594 MB/s | 72.7 -> **21.8 us** (3.3x) | 358.8 -> **30.9 ms** (**12x**) | 2x | 5.0 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,168 MB/s**, SSE2 `find_byte` **43,011 MB/s**, statcache **72.7 -> 21.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **358.8 ms** to **30.9 ms** (**11.6x faster**, saving **655.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 472 ms | 115 ms | 457 ms | `ccache`: 131 ms · `sccache`: 142 ms | **145 ms** (3.2x) | **2.9 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 181 ms | 59 ms | 169 ms | `sccache`: 141 ms | **61 ms** (2.8x) | **4.3 ms** (39x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4876 ms | 4502 ms | 4876 ms | Gradle `--build-cache`: 4031 ms | — | **2.7 ms** (1826x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 411 ms | 139 ms | 375 ms | `ccache`: 134 ms · `sccache`: 150 ms | **168 ms** (2.2x) | **4.1 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 230 ms | 103 ms | 227 ms | `sccache`: 203 ms | **76 ms** (3.0x) | **4.5 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5087 ms | 5043 ms | 5087 ms | Gradle `--build-cache`: 4709 ms | — | **4.1 ms** (1235x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 434 ms | 143 ms | 437 ms | `ccache`: 297 ms · `sccache`: 165 ms | **139 ms** (3.1x) | **1.3 ms** (326x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 177 ms | 67 ms | 176 ms | `sccache`: 162 ms | **48 ms** (3.7x) | **2.1 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4591 ms | 4265 ms | 4591 ms | Gradle `--build-cache`: 4016 ms | — | **1.4 ms** (3256x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 389 ms | 146 ms | 410 ms | `ccache`: 141 ms · `sccache`: 167 ms | **133 ms** (3.1x) | **1.3 ms** (326x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 258 ms | 112 ms | 255 ms | `sccache`: 232 ms | **51 ms** (5.0x) | **1.9 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5470 ms | 5302 ms | 5470 ms | Gradle `--build-cache`: 5081 ms | — | **1.2 ms** (4484x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 684 ms | 198 ms | 583 ms | `ccache`: 241 ms · `sccache`: 292 ms | **225 ms** (2.6x) | **2.0 ms** (292x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 441 ms | 164 ms | 379 ms | `sccache`: 396 ms | **212 ms** (1.8x) | **2.9 ms** (129x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5446 ms | 5308 ms | 5446 ms | Gradle `--build-cache`: 3535 ms | — | **2.6 ms** (2086x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1609 ms | 225 ms | 1627 ms | `ccache`: 516 ms · `sccache`: 883 ms | **254 ms** (6.4x) | **5.9 ms** (274x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 409 ms | 192 ms | 452 ms | `sccache`: 524 ms | **182 ms** (2.5x) | **6.2 ms** (73x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6036 ms | 5930 ms | 6036 ms | Gradle `--build-cache`: 5586 ms | — | **10.1 ms** (598x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **191**.
