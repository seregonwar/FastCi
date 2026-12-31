# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a27a0a5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,529** (23x) | **14,749** (13x) | **1,051** (1.7x) MB/s | 357 MB/s | 84.8 -> **12.7 us** (6.7x) | 83.0 -> **7.6 ms** (**11x**) | 1x | 19.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **13,661** (37x) | **12,164** (8.3x) | **937** (1.17x) MB/s | 452 MB/s | 75.9 -> **10.4 us** (7.3x) | 85.7 -> **8.9 ms** (**9.7x**) | 1x | 59.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,532** (21x) | **61,765** (17x) | **1,474** (2.0x) MB/s | 2,825 MB/s | 33.3 -> **4.9 us** (6.8x) | 10.3 -> **1.4 ms** (**7.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,308** (49x) | **12,723** (4.3x) | **877** (1.24x) MB/s | 2,487 MB/s | 51.7 -> **8.2 us** (6.3x) | 15.1 -> **2.0 ms** (**7.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,063** (20x) | **16,484** (5.9x) | **1,049** (1.42x) MB/s | 897 MB/s | 139.5 -> **18.4 us** (7.6x) | 39.7 -> **8.7 ms** (**4.6x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,983** (21x) | **39,461** (12x) | **1,462** (2.0x) MB/s | 601 MB/s | 75.6 -> **21.8 us** (3.5x) | 384.9 -> **35.8 ms** (**11x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 22.2ms -> 35.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,983 MB/s**, SSE2 `find_byte` **39,461 MB/s**, statcache **75.6 -> 21.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **384.9 ms** to **35.8 ms** (**10.8x faster**, saving **698.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 521 ms | 140 ms | 517 ms | `ccache`: 136 ms · `sccache`: 158 ms | **165 ms** (3.1x) | **3.8 ms** (135x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 185 ms | 65 ms | 180 ms | `sccache`: 169 ms | **70 ms** (2.6x) | **5.2 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5318 ms | 5555 ms | 5318 ms | Gradle `--build-cache`: 4942 ms | — | **3.2 ms** (1641x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 442 ms | 105 ms | 233 ms | `ccache`: 79 ms · `sccache`: 84 ms | **99 ms** (2.4x) | **3.9 ms** (59x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 144 ms | 65 ms | 142 ms | `sccache`: 124 ms | **49 ms** (2.9x) | **3.7 ms** (38x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2456 ms | 2434 ms | 2456 ms | Gradle `--build-cache`: 2273 ms | — | **3.0 ms** (833x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 341 ms | 97 ms | 339 ms | `ccache`: 95 ms · `sccache`: 111 ms | **91 ms** (3.7x) | **0.8 ms** (398x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 143 ms | 49 ms | 135 ms | `sccache`: 115 ms | **34 ms** (3.9x) | **1.6 ms** (86x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3928 ms | 3984 ms | 3928 ms | Gradle `--build-cache`: 3451 ms | — | **0.8 ms** (4972x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 353 ms | 132 ms | 584 ms | `ccache`: 128 ms · `sccache`: 153 ms | **123 ms** (4.8x) | **1.3 ms** (464x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 226 ms | 101 ms | 226 ms | `sccache`: 199 ms | **47 ms** (4.8x) | **1.7 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4755 ms | 4692 ms | 4755 ms | Gradle `--build-cache`: 4385 ms | — | **1.2 ms** (3930x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 774 ms | 180 ms | 714 ms | `ccache`: 374 ms · `sccache`: 277 ms | **270 ms** (2.6x) | **2.2 ms** (320x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 506 ms | 198 ms | 468 ms | `sccache`: 483 ms | **175 ms** (2.7x) | **2.8 ms** (167x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5209 ms | 5190 ms | 5209 ms | Gradle `--build-cache`: 4586 ms | — | **3.0 ms** (1754x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1748 ms | 246 ms | 1760 ms | `ccache`: 388 ms · `sccache`: 832 ms | **286 ms** (6.2x) | **6.4 ms** (274x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 476 ms | 197 ms | 427 ms | `sccache`: 559 ms | **187 ms** (2.3x) | **6.8 ms** (63x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6154 ms | 6030 ms | 6154 ms | Gradle `--build-cache`: 5586 ms | — | **10.6 ms** (580x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **206**.
