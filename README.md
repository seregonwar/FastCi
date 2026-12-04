# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`be813af`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,976** (21x) | **16,121** (16x) | **1,046** (1.8x) MB/s | 339 MB/s | 99.8 -> **16.8 us** (5.9x) | 93.2 -> **6.9 ms** (**13x**) | 1x | 17.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,206** (38x) | **12,077** (8.2x) | **937** (1.18x) MB/s | 446 MB/s | 75.4 -> **10.0 us** (7.6x) | 110.6 -> **8.3 ms** (**13x**) | 1x | 52.6 MiB |
| **Linux x64 (GCC)** | ASM | **8,857** (20x) | **46,474** (14x) | **1,527** (2.1x) MB/s | 2,319 MB/s | 41.7 -> **8.9 us** (4.7x) | 16.9 -> **2.3 ms** (**7.4x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,910** (48x) | **12,736** (4.0x) | **873** (1.24x) MB/s | 2,247 MB/s | 52.4 -> **8.3 us** (6.3x) | 16.0 -> **2.1 ms** (**7.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,277** (16x) | **16,086** (5.7x) | **1,191** (1.7x) MB/s | 715 MB/s | 104.8 -> **35.1 us** (3.0x) | 42.6 -> **6.9 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,358** (21x) | **56,899** (14x) | **1,398** (3.1x) MB/s | 748 MB/s | 67.3 -> **18.5 us** (3.6x) | 365.2 -> **25.3 ms** (**14x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 21.9x -> 16.2x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,358 MB/s**, SSE2 `find_byte` **56,899 MB/s**, statcache **67.3 -> 18.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **365.2 ms** to **25.3 ms** (**14.4x faster**, saving **679.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 825 ms | 165 ms | 562 ms | `ccache`: 163 ms · `sccache`: 186 ms | **208 ms** (2.7x) | **3.2 ms** (175x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 202 ms | 77 ms | 206 ms | `sccache`: 191 ms | **134 ms** (1.5x) | **4.2 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5527 ms | 5666 ms | 5527 ms | Gradle `--build-cache`: 5138 ms | — | **3.7 ms** (1486x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 404 ms | 90 ms | 253 ms | `ccache`: 85 ms · `sccache`: 94 ms | **109 ms** (2.3x) | **3.1 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 164 ms | 74 ms | 161 ms | `sccache`: 145 ms | **119 ms** (1.35x) | **4.0 ms** (40x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2801 ms | 2787 ms | 2801 ms | Gradle `--build-cache`: 2600 ms | — | **2.6 ms** (1077x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 467 ms | 150 ms | 456 ms | `ccache`: 150 ms · `sccache`: 166 ms | **142 ms** (3.2x) | **1.3 ms** (346x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 195 ms | 74 ms | 197 ms | `sccache`: 187 ms | **111 ms** (1.8x) | **2.0 ms** (97x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4735 ms | 4612 ms | 4735 ms | Gradle `--build-cache`: 4147 ms | — | **1.5 ms** (3243x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 391 ms | 141 ms | 385 ms | `ccache`: 142 ms · `sccache`: 157 ms | **129 ms** (3.0x) | **1.2 ms** (318x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 242 ms | 109 ms | 242 ms | `sccache`: 223 ms | **144 ms** (1.7x) | **1.9 ms** (128x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5331 ms | 5260 ms | 5331 ms | Gradle `--build-cache`: 4728 ms | — | **1.2 ms** (4299x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 738 ms | 183 ms | 720 ms | `ccache`: 362 ms · `sccache`: 249 ms | **211 ms** (3.4x) | **3.1 ms** (233x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 483 ms | 192 ms | 487 ms | `sccache`: 406 ms | **423 ms** (1.15x) | **4.2 ms** (116x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5718 ms | 4998 ms | 5718 ms | Gradle `--build-cache`: 4482 ms | — | **4.1 ms** (1391x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1293 ms | 201 ms | 1340 ms | `ccache`: 271 ms · `sccache`: 974 ms | **225 ms** (6.0x) | **5.2 ms** (258x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 392 ms | 175 ms | 395 ms | `sccache`: 574 ms | **289 ms** (1.37x) | **5.0 ms** (78x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5242 ms | 5088 ms | 5242 ms | Gradle `--build-cache`: 4793 ms | — | **8.4 ms** (623x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **153**.
