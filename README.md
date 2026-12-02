# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a24c7aa`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,868** (23x) | **16,068** (16x) | **1,046** (1.8x) MB/s | 329 MB/s | 176.3 -> **21.1 us** (8.3x) | 118.4 -> **10.4 ms** (**11x**) | 1x | 21.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,360** (24x) | **8,147** (8.3x) | **736** (1.17x) MB/s | 288 MB/s | 181.6 -> **15.6 us** (12x) | 151.4 -> **12.1 ms** (**13x**) | 1x | 49.3 MiB |
| **Linux x64 (GCC)** | ASM | **9,517** (21x) | **62,500** (17x) | **1,479** (2.0x) MB/s | 2,694 MB/s | 32.6 -> **4.5 us** (7.3x) | 16.2 -> **1.4 ms** (**12x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,910** (46x) | **12,709** (4.0x) | **875** (1.23x) MB/s | 2,382 MB/s | 51.0 -> **6.1 us** (8.3x) | 21.3 -> **2.2 ms** (**9.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,486** (24x) | **15,936** (7.3x) | **1,230** (1.7x) MB/s | 1,252 MB/s | 56.7 -> **15.2 us** (3.7x) | 26.8 -> **4.6 ms** (**5.9x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,954** (21x) | **29,769** (12x) | **1,225** (2.1x) MB/s | 482 MB/s | 132.0 -> **54.2 us** (2.4x) | 484.2 -> **47.1 ms** (**10x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.7ms -> 10.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 27.1ms -> 47.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,954 MB/s**, SSE2 `find_byte` **29,769 MB/s**, statcache **132.0 -> 54.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **484.2 ms** to **47.1 ms** (**10.3x faster**, saving **874.0 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 596 ms | 177 ms | 570 ms | `ccache`: 170 ms · `sccache`: 194 ms | **398 ms** (1.43x) | **3.5 ms** (162x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 201 ms | 78 ms | 202 ms | `sccache`: 191 ms | **123 ms** (1.6x) | **4.8 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 6034 ms | 5658 ms | 6034 ms | Gradle `--build-cache`: 5050 ms | — | **3.5 ms** (1724x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 588 ms | 142 ms | 375 ms | `ccache`: 136 ms · `sccache`: 153 ms | **294 ms** (1.27x) | **3.9 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 233 ms | 105 ms | 229 ms | `sccache`: 203 ms | **106 ms** (2.2x) | **4.9 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4787 ms | 4639 ms | 4787 ms | Gradle `--build-cache`: 4272 ms | — | **4.9 ms** (969x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 106 ms | 350 ms | `ccache`: 142 ms · `sccache`: 121 ms | **109 ms** (3.2x) | **0.8 ms** (455x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 144 ms | 49 ms | 133 ms | `sccache`: 125 ms | **68 ms** (2.0x) | **1.6 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4065 ms | 3995 ms | 4065 ms | Gradle `--build-cache`: 3702 ms | — | **0.8 ms** (5081x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 392 ms | 145 ms | 399 ms | `ccache`: 147 ms · `sccache`: 164 ms | **146 ms** (2.7x) | **1.2 ms** (341x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 107 ms | 245 ms | `sccache`: 214 ms | **97 ms** (2.5x) | **1.9 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5125 ms | 5054 ms | 5125 ms | Gradle `--build-cache`: 4661 ms | — | **1.2 ms** (4133x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 581 ms | 144 ms | 636 ms | `ccache`: 284 ms · `sccache`: 361 ms | **365 ms** (1.7x) | **2.5 ms** (253x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 673 ms | 281 ms | 683 ms | `sccache`: 728 ms | **447 ms** (1.5x) | **3.7 ms** (183x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6714 ms | 5470 ms | 6714 ms | Gradle `--build-cache`: 5647 ms | — | **4.6 ms** (1472x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2316 ms | 307 ms | 2304 ms | `ccache`: 447 ms · `sccache`: 1583 ms | **518 ms** (4.4x) | **10.7 ms** (215x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 527 ms | 240 ms | 528 ms | `sccache`: 907 ms | **327 ms** (1.6x) | **9.0 ms** (59x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8229 ms | 8216 ms | 8229 ms | Gradle `--build-cache`: 7465 ms | — | **16.8 ms** (490x) |

Total archived runs in [`history.json`](history.json): **103**.
