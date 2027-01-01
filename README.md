# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`47bdcce`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,926** (21x) | **30,433** (14x) | **1,372** (3.0x) MB/s | 684 MB/s | 70.9 -> **13.8 us** (5.1x) | 71.6 -> **6.4 ms** (**11x**) | 1x | 27.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,425** (24x) | **7,943** (8.0x) | **737** (1.24x) MB/s | 280 MB/s | 96.5 -> **15.0 us** (6.4x) | 142.0 -> **12.6 ms** (**11x**) | 1x | 64.2 MiB |
| **Linux x64 (GCC)** | ASM | **8,042** (21x) | **40,996** (14x) | **1,286** (2.2x) MB/s | 1,870 MB/s | 48.0 -> **10.8 us** (4.4x) | 19.5 -> **2.9 ms** (**6.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,968** (48x) | **12,397** (3.9x) | **877** (1.24x) MB/s | 2,403 MB/s | 53.2 -> **8.1 us** (6.5x) | 17.8 -> **2.0 ms** (**9.0x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,163** (21x) | **14,068** (5.9x) | **1,011** (1.7x) MB/s | 1,278 MB/s | 60.4 -> **13.5 us** (4.5x) | 36.9 -> **5.7 ms** (**6.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,988** (21x) | **36,036** (12x) | **1,216** (2.0x) MB/s | 463 MB/s | 149.6 -> **45.9 us** (3.3x) | 477.1 -> **46.2 ms** (**10x**) | 2x | 5.1 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,988 MB/s**, SSE2 `find_byte` **36,036 MB/s**, statcache **149.6 -> 45.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **477.1 ms** to **46.2 ms** (**10.3x faster**, saving **861.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 380 ms | 129 ms | 384 ms | `ccache`: 132 ms · `sccache`: 153 ms | **145 ms** (2.6x) | **8.9 ms** (43x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 181 ms | 69 ms | 182 ms | `sccache`: 181 ms | **72 ms** (2.5x) | **8.7 ms** (21x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4095 ms | 4075 ms | 4095 ms | Gradle `--build-cache`: 3653 ms | — | **3.5 ms** (1163x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 385 ms | 137 ms | 377 ms | `ccache`: 139 ms · `sccache`: 156 ms | **161 ms** (2.3x) | **9.6 ms** (39x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 110 ms | 239 ms | `sccache`: 209 ms | **77 ms** (3.1x) | **10.4 ms** (23x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4983 ms | 4952 ms | 4983 ms | Gradle `--build-cache`: 4637 ms | — | **4.4 ms** (1130x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 544 ms | 161 ms | 551 ms | `ccache`: 171 ms · `sccache`: 182 ms | **133 ms** (4.1x) | **5.8 ms** (94x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 197 ms | 76 ms | 197 ms | `sccache`: 183 ms | **55 ms** (3.6x) | **6.4 ms** (31x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5469 ms | 5520 ms | 5469 ms | Gradle `--build-cache`: 5099 ms | — | **1.8 ms** (3038x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 346 ms | 128 ms | 344 ms | `ccache`: 124 ms · `sccache`: 138 ms | **101 ms** (3.4x) | **3.8 ms** (91x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 213 ms | 98 ms | 212 ms | `sccache`: 188 ms | **44 ms** (4.8x) | **4.0 ms** (53x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4634 ms | 4576 ms | 4634 ms | Gradle `--build-cache`: 4403 ms | — | **1.3 ms** (3648x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 655 ms | 167 ms | 688 ms | `ccache`: 268 ms · `sccache`: 254 ms | **168 ms** (4.1x) | **11.8 ms** (59x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 411 ms | 160 ms | 394 ms | `sccache`: 419 ms | **167 ms** (2.4x) | **11.2 ms** (35x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3606 ms | 3588 ms | 3606 ms | Gradle `--build-cache`: 3187 ms | — | **3.4 ms** (1051x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2103 ms | 263 ms | 2127 ms | `ccache`: 385 ms · `sccache`: 982 ms | **304 ms** (7.0x) | **30.6 ms** (69x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 509 ms | 217 ms | 511 ms | `sccache`: 631 ms | **189 ms** (2.7x) | **36.4 ms** (14x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8330 ms | 8988 ms | 8330 ms | Gradle `--build-cache`: 8710 ms | — | **7.8 ms** (1075x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **231**.
