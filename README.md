# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ac65cd8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,453** (26x) | **23,350** (19x) | **1,314** (1.8x) MB/s | 476 MB/s | 96.9 -> **10.3 us** (9.4x) | 69.2 -> **6.3 ms** (**11x**) | 1x | 22.4 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,522** (25x) | **7,929** (7.8x) | **739** (1.20x) MB/s | 303 MB/s | 161.2 -> **14.6 us** (11x) | 156.2 -> **10.5 ms** (**15x**) | 1x | 48.2 MiB |
| **Linux x64 (GCC)** | ASM | **9,392** (21x) | **64,138** (18x) | **1,451** (2.0x) MB/s | 2,559 MB/s | 33.5 -> **4.3 us** (7.8x) | 16.7 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,079** (48x) | **12,519** (4.0x) | **877** (1.24x) MB/s | 2,329 MB/s | 50.8 -> **6.4 us** (7.9x) | 31.4 -> **2.0 ms** (**15x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,472** (24x) | **16,327** (5.8x) | **1,201** (1.7x) MB/s | 1,585 MB/s | 67.2 -> **20.7 us** (3.2x) | 33.9 -> **5.4 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,094** (21x) | **39,435** (13x) | **1,216** (2.0x) MB/s | 503 MB/s | 127.7 -> **52.1 us** (2.4x) | 424.8 -> **41.0 ms** (**10x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.1ms -> 41.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,094 MB/s**, SSE2 `find_byte` **39,435 MB/s**, statcache **127.7 -> 52.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **424.8 ms** to **41.0 ms** (**10.4x faster**, saving **767.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 593 ms | 100 ms | 342 ms | `ccache`: 101 ms | **228 ms** (1.5x) | **2.4 ms** (143x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 138 ms | 46 ms | 126 ms | `sccache`: n/a | **78 ms** (1.6x) | **3.4 ms** (38x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3771 ms | 3704 ms | 3771 ms | Gradle `--build-cache`: 3624 ms | — | **2.5 ms** (1533x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 529 ms | 143 ms | 375 ms | `ccache`: 137 ms | **306 ms** (1.23x) | **4.1 ms** (91x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 241 ms | 107 ms | 241 ms | `sccache`: n/a | **117 ms** (2.1x) | **5.1 ms** (48x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5433 ms | 5216 ms | 5433 ms | Gradle `--build-cache`: 4923 ms | — | **4.3 ms** (1264x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 364 ms | 111 ms | 363 ms | `ccache`: 110 ms | **117 ms** (3.1x) | **0.8 ms** (466x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 155 ms | 56 ms | 151 ms | `sccache`: 131 ms | **71 ms** (2.1x) | **1.6 ms** (93x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3876 ms | 4159 ms | 3876 ms | Gradle `--build-cache`: 3767 ms | — | **0.8 ms** (4614x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 360 ms | 135 ms | 357 ms | `ccache`: 151 ms | **136 ms** (2.6x) | **1.1 ms** (328x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 220 ms | 101 ms | 224 ms | `sccache`: 201 ms | **110 ms** (2.0x) | **1.8 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4821 ms | 4729 ms | 4821 ms | Gradle `--build-cache`: 4383 ms | — | **1.2 ms** (3857x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 753 ms | 145 ms | 652 ms | `ccache`: 249 ms | **259 ms** (2.5x) | **1.8 ms** (354x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 381 ms | 147 ms | 368 ms | `sccache`: 411 ms | **382 ms** (0.96x) | **2.6 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3692 ms | 3430 ms | 3692 ms | Gradle `--build-cache`: 3248 ms | — | **3.1 ms** (1180x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2270 ms | 296 ms | 2249 ms | `ccache`: 408 ms | **2381 ms** (0.94x) | **10.5 ms** (214x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 503 ms | 240 ms | 507 ms | `sccache`: n/a | **299 ms** (1.7x) | **8.9 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7977 ms | 7873 ms | 7977 ms | Gradle `--build-cache`: 7302 ms | — | **16.4 ms** (486x) |

Total archived runs in [`history.json`](history.json): **87**.
