# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a68868d`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,573** (26x) | **22,447** (18x) | **1,313** (1.8x) MB/s | 498 MB/s | 63.1 -> **8.3 us** (7.6x) | 58.4 -> **5.0 ms** (**12x**) | 1x | 19.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,356** (24x) | **7,916** (8.1x) | **736** (1.23x) MB/s | 283 MB/s | 100.0 -> **17.9 us** (5.6x) | 150.7 -> **12.3 ms** (**12x**) | 1x | 51.2 MiB |
| **Linux x64 (GCC)** | ASM | **7,687** (21x) | **43,351** (15x) | **1,178** (2.0x) MB/s | 2,245 MB/s | 41.1 -> **6.5 us** (6.4x) | 17.0 -> **1.8 ms** (**9.4x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,048** (46x) | **12,598** (4.0x) | **876** (1.24x) MB/s | 2,313 MB/s | 52.1 -> **8.3 us** (6.3x) | 16.5 -> **2.0 ms** (**8.2x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,575** (22x) | **5,522** (2.4x) | **1,068** (1.6x) MB/s | 953 MB/s | 62.4 -> **14.7 us** (4.2x) | 36.7 -> **6.1 ms** (**6.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **11,000** (21x) | **66,778** (16x) | **1,445** (3.1x) MB/s | 804 MB/s | 61.9 -> **16.4 us** (3.8x) | 494.3 -> **23.8 ms** (**21x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **11,000 MB/s**, SSE2 `find_byte` **66,778 MB/s**, statcache **61.9 -> 16.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **494.3 ms** to **23.8 ms** (**20.8x faster**, saving **941.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 522 ms | 97 ms | 346 ms | `ccache`: 104 ms · `sccache`: 117 ms | **122 ms** (2.8x) | **2.1 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 142 ms | 48 ms | 132 ms | `sccache`: 113 ms | **48 ms** (2.7x) | **3.2 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3618 ms | 3951 ms | 3618 ms | Gradle `--build-cache`: 3524 ms | — | **2.3 ms** (1566x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 419 ms | 144 ms | 394 ms | `ccache`: 140 ms · `sccache`: 160 ms | **172 ms** (2.3x) | **4.5 ms** (88x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 247 ms | 112 ms | 250 ms | `sccache`: 222 ms | **83 ms** (3.0x) | **5.3 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5128 ms | 5086 ms | 5128 ms | Gradle `--build-cache`: 4662 ms | — | **4.1 ms** (1251x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 465 ms | 122 ms | 567 ms | `ccache`: 125 ms · `sccache`: 140 ms | **115 ms** (4.9x) | **1.1 ms** (506x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 170 ms | 60 ms | 170 ms | `sccache`: 139 ms | **43 ms** (3.9x) | **2.0 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4990 ms | 4827 ms | 4990 ms | Gradle `--build-cache`: 4178 ms | — | **1.1 ms** (4664x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 393 ms | 140 ms | 386 ms | `ccache`: 139 ms · `sccache`: 160 ms | **132 ms** (2.9x) | **1.4 ms** (272x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 244 ms | 110 ms | 243 ms | `sccache`: 221 ms | **54 ms** (4.5x) | **1.8 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5309 ms | 5238 ms | 5309 ms | Gradle `--build-cache`: 4847 ms | — | **1.2 ms** (4316x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 737 ms | 191 ms | 758 ms | `ccache`: 306 ms · `sccache`: 287 ms | **244 ms** (3.1x) | **2.4 ms** (317x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 697 ms | 299 ms | 693 ms | `sccache`: 586 ms | **220 ms** (3.1x) | **2.8 ms** (248x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5389 ms | 4166 ms | 5389 ms | Gradle `--build-cache`: 5256 ms | — | **5.0 ms** (1089x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1255 ms | 181 ms | 1262 ms | `ccache`: 257 ms · `sccache`: 680 ms | **334 ms** (3.8x) | **4.7 ms** (266x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 394 ms | 165 ms | 381 ms | `sccache`: 451 ms | **144 ms** (2.6x) | **4.4 ms** (87x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 4669 ms | 4694 ms | 4669 ms | Gradle `--build-cache`: 4334 ms | — | **7.2 ms** (649x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **177**.
