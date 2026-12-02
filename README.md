# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`fc1084c`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,997** (21x) | **20,391** (18x) | **1,321** (1.8x) MB/s | 461 MB/s | 121.3 -> **18.7 us** (6.5x) | 118.0 -> **8.2 ms** (**14x**) | 1x | 23.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,191** (24x) | **7,619** (7.6x) | **736** (1.20x) MB/s | 300 MB/s | 175.9 -> **15.7 us** (11x) | 162.1 -> **11.2 ms** (**14x**) | 1x | 48.8 MiB |
| **Linux x64 (GCC)** | ASM | **7,561** (21x) | **41,007** (14x) | **1,137** (2.0x) MB/s | 2,081 MB/s | 40.7 -> **5.7 us** (7.2x) | 20.7 -> **2.0 ms** (**10x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,301** (47x) | **12,493** (4.0x) | **872** (1.24x) MB/s | 2,266 MB/s | 50.6 -> **6.3 us** (8.0x) | 27.6 -> **1.9 ms** (**15x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,822** (25x) | **16,107** (5.9x) | **781** (1.25x) MB/s | 988 MB/s | 153.0 -> **39.9 us** (3.8x) | 107.8 -> **5.8 ms** (**19x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,946** (21x) | **29,836** (10x) | **1,203** (2.0x) MB/s | 442 MB/s | 130.1 -> **52.5 us** (2.5x) | 358.4 -> **35.6 ms** (**10x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.2ms -> 5.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,946 MB/s**, SSE2 `find_byte` **29,836 MB/s**, statcache **130.1 -> 52.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **358.4 ms** to **35.6 ms** (**10.1x faster**, saving **645.7 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 549 ms | 162 ms | 593 ms | `ccache`: 144 ms | **323 ms** (1.8x) | **2.9 ms** (206x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 174 ms | 67 ms | 176 ms | `sccache`: n/a | **104 ms** (1.7x) | **3.8 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4415 ms | 4439 ms | 4415 ms | Gradle `--build-cache`: 3773 ms | — | **2.9 ms** (1512x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 146 ms | 419 ms | `ccache`: 142 ms | **313 ms** (1.34x) | **4.4 ms** (95x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 108 ms | 238 ms | `sccache`: n/a | **119 ms** (2.0x) | **5.2 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5263 ms | 5190 ms | 5263 ms | Gradle `--build-cache`: 4771 ms | — | **4.5 ms** (1183x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 487 ms | 140 ms | 485 ms | `ccache`: 139 ms | **151 ms** (3.2x) | **1.1 ms** (462x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 188 ms | 69 ms | 193 ms | `sccache`: 172 ms | **95 ms** (2.0x) | **2.5 ms** (78x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5518 ms | 4923 ms | 5518 ms | Gradle `--build-cache`: 5041 ms | — | **1.2 ms** (4716x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 381 ms | 139 ms | 377 ms | `ccache`: 136 ms | **143 ms** (2.6x) | **1.2 ms** (314x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 231 ms | 106 ms | 232 ms | `sccache`: 210 ms | **96 ms** (2.4x) | **1.9 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4867 ms | 4823 ms | 4867 ms | Gradle `--build-cache`: 4583 ms | — | **1.2 ms** (4022x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 789 ms | 283 ms | 809 ms | `ccache`: 402 ms | **374 ms** (2.2x) | **4.0 ms** (204x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 506 ms | 231 ms | 508 ms | `sccache`: 592 ms | **334 ms** (1.5x) | **2.7 ms** (189x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5803 ms | 5123 ms | 5803 ms | Gradle `--build-cache`: 5680 ms | — | **3.1 ms** (1854x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2260 ms | 297 ms | 2251 ms | `ccache`: 412 ms | **2323 ms** (0.97x) | **11.0 ms** (204x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 498 ms | 229 ms | 501 ms | `sccache`: n/a | **320 ms** (1.6x) | **9.0 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8109 ms | 7708 ms | 8109 ms | Gradle `--build-cache`: 7327 ms | — | **16.4 ms** (495x) |

Total archived runs in [`history.json`](history.json): **79**.
