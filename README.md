# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b902a1c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,495** (26x) | **23,143** (19x) | **1,309** (1.9x) MB/s | 488 MB/s | 103.9 -> **8.8 us** (12x) | 64.3 -> **5.9 ms** (**11x**) | 1x | 20.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,674** (25x) | **7,978** (7.9x) | **738** (1.21x) MB/s | 300 MB/s | 159.5 -> **13.3 us** (12x) | 126.4 -> **10.5 ms** (**12x**) | 1x | 55.2 MiB |
| **Linux x64 (GCC)** | ASM | **8,920** (20x) | **45,102** (13x) | **1,526** (2.1x) MB/s | 2,378 MB/s | 40.9 -> **8.9 us** (4.6x) | 16.2 -> **2.3 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,713** (52x) | **16,777** (5.5x) | **1,010** (1.26x) MB/s | 2,945 MB/s | 43.0 -> **6.3 us** (6.8x) | 9.6 -> **1.3 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,745** (25x) | **13,230** (5.4x) | **874** (1.34x) MB/s | 407 MB/s | 63.7 -> **13.4 us** (4.8x) | 53.6 -> **9.7 ms** (**5.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,045** (21x) | **31,763** (11x) | **1,220** (2.1x) MB/s | 440 MB/s | 115.3 -> **35.7 us** (3.2x) | 554.9 -> **46.4 ms** (**12x**) | 2x | 5.7 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,045 MB/s**, SSE2 `find_byte` **31,763 MB/s**, statcache **115.3 -> 35.7 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **554.9 ms** to **46.4 ms** (**12.0x faster**, saving **1017.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 577 ms | 110 ms | 360 ms | `ccache`: 109 ms · `sccache`: 123 ms | **128 ms** (2.8x) | **2.2 ms** (160x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 152 ms | 56 ms | 150 ms | `sccache`: 135 ms | **100 ms** (1.5x) | **3.5 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4114 ms | 3940 ms | 4114 ms | Gradle `--build-cache`: 3979 ms | — | **2.4 ms** (1729x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 538 ms | 134 ms | 357 ms | `ccache`: 129 ms · `sccache`: 154 ms | **172 ms** (2.1x) | **4.7 ms** (77x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 232 ms | 104 ms | 231 ms | `sccache`: 206 ms | **164 ms** (1.41x) | **4.8 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5024 ms | 4928 ms | 5024 ms | Gradle `--build-cache`: 5236 ms | — | **4.7 ms** (1078x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 436 ms | 145 ms | 443 ms | `ccache`: 149 ms · `sccache`: 165 ms | **137 ms** (3.2x) | **1.3 ms** (352x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 178 ms | 77 ms | 181 ms | `sccache`: 177 ms | **103 ms** (1.8x) | **2.2 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4816 ms | 4852 ms | 4816 ms | Gradle `--build-cache`: 4226 ms | — | **1.6 ms** (2991x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 238 ms | 82 ms | 249 ms | `ccache`: 79 ms · `sccache`: 88 ms | **72 ms** (3.4x) | **0.9 ms** (286x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 150 ms | 69 ms | 148 ms | `sccache`: 132 ms | **88 ms** (1.7x) | **1.3 ms** (116x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2591 ms | 2560 ms | 2591 ms | Gradle `--build-cache`: 2325 ms | — | **0.8 ms** (3160x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 827 ms | 221 ms | 951 ms | `ccache`: 369 ms · `sccache`: 359 ms | **367 ms** (2.6x) | **3.1 ms** (304x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 622 ms | 247 ms | 503 ms | `sccache`: 551 ms | **448 ms** (1.12x) | **6.3 ms** (80x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 11023 ms | 7248 ms | 11023 ms | Gradle `--build-cache`: 6007 ms | — | **6.9 ms** (1605x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2306 ms | 291 ms | 2283 ms | `ccache`: 418 ms · `sccache`: 1618 ms | **537 ms** (4.2x) | **10.0 ms** (228x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 532 ms | 242 ms | 518 ms | `sccache`: 795 ms | **419 ms** (1.24x) | **9.2 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8398 ms | 8094 ms | 8398 ms | Gradle `--build-cache`: 7660 ms | — | **16.2 ms** (518x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **141**.
