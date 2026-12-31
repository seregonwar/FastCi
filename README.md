# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`5d95735`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,500** (26x) | **20,742** (17x) | **1,313** (1.9x) MB/s | 488 MB/s | 70.3 -> **8.8 us** (8.0x) | 63.4 -> **5.4 ms** (**12x**) | 1x | 23.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,286** (24x) | **7,362** (7.4x) | **724** (1.22x) MB/s | 292 MB/s | 103.9 -> **15.2 us** (6.8x) | 163.2 -> **12.1 ms** (**14x**) | 1x | 50.5 MiB |
| **Linux x64 (GCC)** | ASM | **8,030** (21x) | **21,470** (12x) | **1,277** (2.1x) MB/s | 1,861 MB/s | 46.2 -> **9.7 us** (4.8x) | 19.2 -> **2.8 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,257** (46x) | **12,236** (3.9x) | **877** (1.24x) MB/s | 2,354 MB/s | 51.7 -> **8.4 us** (6.1x) | 16.7 -> **1.9 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,326** (24x) | **11,121** (5.7x) | **786** (1.06x) MB/s | 1,264 MB/s | 81.9 -> **13.0 us** (6.3x) | 40.5 -> **5.3 ms** (**7.7x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,198** (21x) | **44,810** (15x) | **1,458** (2.0x) MB/s | 596 MB/s | 75.5 -> **28.7 us** (2.6x) | 310.3 -> **26.3 ms** (**12x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,198 MB/s**, SSE2 `find_byte` **44,810 MB/s**, statcache **75.5 -> 28.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **310.3 ms** to **26.3 ms** (**11.8x faster**, saving **567.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 570 ms | 104 ms | 352 ms | `ccache`: 106 ms · `sccache`: 116 ms | **119 ms** (3.0x) | **2.2 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 149 ms | 53 ms | 142 ms | `sccache`: 126 ms | **53 ms** (2.7x) | **3.4 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4331 ms | 3984 ms | 4331 ms | Gradle `--build-cache`: 3925 ms | — | **2.4 ms** (1843x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 433 ms | 148 ms | 399 ms | `ccache`: 144 ms · `sccache`: 174 ms | **188 ms** (2.1x) | **5.0 ms** (80x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 252 ms | 115 ms | 250 ms | `sccache`: 228 ms | **85 ms** (2.9x) | **5.1 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5865 ms | 5599 ms | 5865 ms | Gradle `--build-cache`: 5303 ms | — | **4.0 ms** (1452x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 550 ms | 165 ms | 566 ms | `ccache`: 166 ms · `sccache`: 188 ms | **156 ms** (3.6x) | **1.4 ms** (401x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 203 ms | 79 ms | 203 ms | `sccache`: 210 ms | **57 ms** (3.6x) | **2.3 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5685 ms | 5565 ms | 5685 ms | Gradle `--build-cache`: 5170 ms | — | **1.7 ms** (3404x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 352 ms | 133 ms | 361 ms | `ccache`: 127 ms · `sccache`: 142 ms | **122 ms** (3.0x) | **1.2 ms** (306x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 223 ms | 101 ms | 224 ms | `sccache`: 194 ms | **45 ms** (5.0x) | **1.7 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4808 ms | 4698 ms | 4808 ms | Gradle `--build-cache`: 4485 ms | — | **1.1 ms** (4181x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 786 ms | 179 ms | 845 ms | `ccache`: 298 ms · `sccache`: 275 ms | **239 ms** (3.5x) | **2.2 ms** (386x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 468 ms | 189 ms | 536 ms | `sccache`: 536 ms | **191 ms** (2.8x) | **3.2 ms** (167x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5309 ms | 5010 ms | 5309 ms | Gradle `--build-cache`: 4638 ms | — | **2.8 ms** (1930x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1607 ms | 229 ms | 1604 ms | `ccache`: 277 ms · `sccache`: 733 ms | **250 ms** (6.4x) | **5.9 ms** (270x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 407 ms | 179 ms | 399 ms | `sccache`: 500 ms | **166 ms** (2.4x) | **6.2 ms** (64x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6132 ms | 5900 ms | 6132 ms | Gradle `--build-cache`: 6300 ms | — | **10.5 ms** (585x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **179**.
