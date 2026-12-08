# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`f059d4e`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,656** (26x) | **23,182** (19x) | **1,319** (1.9x) MB/s | 485 MB/s | 72.7 -> **9.0 us** (8.0x) | 57.8 -> **3.9 ms** (**15x**) | 1x | 16.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,365** (24x) | **8,007** (8.1x) | **737** (1.21x) MB/s | 286 MB/s | 99.5 -> **14.2 us** (7.0x) | 141.3 -> **10.4 ms** (**14x**) | 1x | 51.1 MiB |
| **Linux x64 (GCC)** | ASM | **10,501** (21x) | **63,990** (16x) | **1,458** (3.2x) MB/s | 2,673 MB/s | 42.1 -> **7.8 us** (5.4x) | 13.8 -> **1.9 ms** (**7.2x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,952** (46x) | **12,757** (4.1x) | **880** (1.25x) MB/s | 1,939 MB/s | 68.0 -> **8.5 us** (8.0x) | 21.8 -> **2.2 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,449** (21x) | **16,690** (5.9x) | **1,208** (1.6x) MB/s | 1,484 MB/s | 52.8 -> **11.7 us** (4.5x) | 30.4 -> **4.8 ms** (**6.3x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,323** (21x) | **67,416** (20x) | **1,495** (3.1x) MB/s | 796 MB/s | 61.9 -> **16.2 us** (3.8x) | 343.2 -> **25.8 ms** (**13x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,323 MB/s**, SSE2 `find_byte` **67,416 MB/s**, statcache **61.9 -> 16.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **343.2 ms** to **25.8 ms** (**13.3x faster**, saving **634.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 639 ms | 98 ms | 340 ms | `ccache`: 96 ms · `sccache`: 111 ms | **114 ms** (3.0x) | **2.0 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 140 ms | 47 ms | 130 ms | `sccache`: 114 ms | **47 ms** (2.8x) | **3.4 ms** (38x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3608 ms | 3850 ms | 3608 ms | Gradle `--build-cache`: 3618 ms | — | **2.2 ms** (1604x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 426 ms | 141 ms | 394 ms | `ccache`: 142 ms · `sccache`: 162 ms | **179 ms** (2.2x) | **4.1 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 240 ms | 109 ms | 242 ms | `sccache`: 222 ms | **81 ms** (3.0x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5263 ms | 5041 ms | 5263 ms | Gradle `--build-cache`: 4797 ms | — | **3.9 ms** (1364x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 369 ms | 126 ms | 373 ms | `ccache`: 126 ms · `sccache`: 158 ms | **118 ms** (3.2x) | **1.2 ms** (322x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 178 ms | 68 ms | 176 ms | `sccache`: 178 ms | **51 ms** (3.4x) | **1.9 ms** (94x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4024 ms | 4144 ms | 4024 ms | Gradle `--build-cache`: 3757 ms | — | **1.4 ms** (2814x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 402 ms | 147 ms | 412 ms | `ccache`: 142 ms · `sccache`: 173 ms | **139 ms** (3.0x) | **1.2 ms** (332x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 242 ms | 111 ms | 252 ms | `sccache`: 230 ms | **58 ms** (4.3x) | **1.9 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5760 ms | 5542 ms | 5760 ms | Gradle `--build-cache`: 5070 ms | — | **1.3 ms** (4535x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 578 ms | 141 ms | 609 ms | `ccache`: 359 ms · `sccache`: 233 ms | **184 ms** (3.3x) | **1.9 ms** (322x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 374 ms | 144 ms | 369 ms | `sccache`: 464 ms | **143 ms** (2.6x) | **2.8 ms** (132x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3161 ms | 3400 ms | 3161 ms | Gradle `--build-cache`: 3233 ms | — | **2.6 ms** (1202x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1247 ms | 182 ms | 1227 ms | `ccache`: 262 ms · `sccache`: 655 ms | **223 ms** (5.5x) | **4.7 ms** (264x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 343 ms | 151 ms | 340 ms | `sccache`: 424 ms | **131 ms** (2.6x) | **5.2 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4465 ms | 4439 ms | 4465 ms | Gradle `--build-cache`: 4250 ms | — | **7.0 ms** (638x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **158**.
