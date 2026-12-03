# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`cecd141`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,486** (26x) | **21,890** (18x) | **1,293** (1.8x) MB/s | 467 MB/s | 90.6 -> **9.8 us** (9.2x) | 64.4 -> **6.5 ms** (**9.8x**) | 1x | 22.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,309** (24x) | **7,994** (8.1x) | **736** (1.18x) MB/s | 288 MB/s | 185.0 -> **16.6 us** (11x) | 146.3 -> **13.4 ms** (**11x**) | 1x | 50.0 MiB |
| **Linux x64 (GCC)** | ASM | **10,031** (20x) | **62,671** (16x) | **1,420** (3.2x) MB/s | 2,537 MB/s | 44.1 -> **8.3 us** (5.3x) | 17.5 -> **2.4 ms** (**7.3x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,833** (46x) | **12,604** (4.0x) | **871** (1.24x) MB/s | 2,411 MB/s | 50.2 -> **6.1 us** (8.3x) | 16.9 -> **2.2 ms** (**7.5x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,009** (24x) | **13,809** (6.6x) | **600** (1.12x) MB/s | 642 MB/s | 102.0 -> **38.7 us** (2.6x) | 64.8 -> **7.9 ms** (**8.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,100** (21x) | **27,504** (18x) | **1,217** (2.0x) MB/s | 482 MB/s | 130.3 -> **53.9 us** (2.4x) | 467.6 -> **42.0 ms** (**11x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.0ms -> 7.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,100 MB/s**, SSE2 `find_byte` **27,504 MB/s**, statcache **130.3 -> 53.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **467.6 ms** to **42.0 ms** (**11.1x faster**, saving **851.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 617 ms | 102 ms | 347 ms | `ccache`: 104 ms · `sccache`: 115 ms | **233 ms** (1.49x) | **2.2 ms** (158x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 147 ms | 52 ms | 147 ms | `sccache`: 130 ms | **98 ms** (1.50x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4092 ms | 3932 ms | 4092 ms | Gradle `--build-cache`: 3466 ms | — | **2.2 ms** (1877x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 575 ms | 148 ms | 399 ms | `ccache`: 143 ms · `sccache`: 159 ms | **314 ms** (1.27x) | **4.4 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 249 ms | 114 ms | 250 ms | `sccache`: 216 ms | **173 ms** (1.45x) | **5.5 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5460 ms | 5276 ms | 5460 ms | Gradle `--build-cache`: 4988 ms | — | **4.6 ms** (1197x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 414 ms | 144 ms | 421 ms | `ccache`: 146 ms · `sccache`: 169 ms | **154 ms** (2.7x) | **1.2 ms** (339x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 194 ms | 77 ms | 217 ms | `sccache`: 206 ms | **119 ms** (1.8x) | **2.1 ms** (105x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4443 ms | 4429 ms | 4443 ms | Gradle `--build-cache`: 4019 ms | — | **1.6 ms** (2866x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 387 ms | 141 ms | 384 ms | `ccache`: 139 ms · `sccache`: 190 ms | **144 ms** (2.7x) | **1.2 ms** (328x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 105 ms | 240 ms | `sccache`: 209 ms | **141 ms** (1.7x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5036 ms | 5006 ms | 5036 ms | Gradle `--build-cache`: 4621 ms | — | **1.3 ms** (3934x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1215 ms | 289 ms | 922 ms | `ccache`: 537 ms · `sccache`: 275 ms | **402 ms** (2.3x) | **2.7 ms** (340x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 591 ms | 211 ms | 541 ms | `sccache`: 550 ms | **383 ms** (1.41x) | **2.7 ms** (200x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6576 ms | 6173 ms | 6576 ms | Gradle `--build-cache`: 5524 ms | — | **3.3 ms** (2011x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2229 ms | 274 ms | 2270 ms | `ccache`: 394 ms · `sccache`: 1489 ms | **513 ms** (4.4x) | **11.3 ms** (201x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 502 ms | 234 ms | 516 ms | `sccache`: 747 ms | **387 ms** (1.33x) | **9.6 ms** (54x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8336 ms | 7988 ms | 8336 ms | Gradle `--build-cache`: 7316 ms | — | **17.3 ms** (482x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **117**.
