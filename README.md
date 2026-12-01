# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0627dd9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,907** (21x) | **16,181** (16x) | **1,044** (1.8x) MB/s | 337 MB/s | 165.4 -> **2.6 us** (64x) | 111.4 -> **10.6 ms** (**11x**) | 1x | 24.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,381** (24x) | **7,511** (7.6x) | **739** (1.18x) MB/s | 281 MB/s | 155.9 -> **1.3 us** (116x) | 146.4 -> **12.5 ms** (**12x**) | 1x | 57.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,808** (20x) | **35,815** (12x) | **1,282** (2.1x) MB/s | 1,875 MB/s | 38.7 -> **1.3 us** (29x) | 22.5 -> **2.8 ms** (**8.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,394** (49x) | **12,703** (4.3x) | **877** (1.24x) MB/s | 2,242 MB/s | 44.4 -> **0.7 us** (66x) | 23.4 -> **2.1 ms** (**11x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,916** (23x) | **19,544** (6.2x) | **1,367** (1.7x) MB/s | 1,582 MB/s | 40.2 -> **0.8 us** (49x) | 23.0 -> **5.3 ms** (**4.3x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,135** (21x) | **35,263** (13x) | **1,142** (2.0x) MB/s | 474 MB/s | 67.6 -> **4.3 us** (16x) | 451.1 -> **31.6 ms** (**14x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.7x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.9ms -> 10.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,135 MB/s**, SSE2 `find_byte` **35,263 MB/s**, statcache **67.6 -> 4.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **451.1 ms** to **31.6 ms** (**14.3x faster**, saving **839.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 586 ms | 172 ms | 567 ms | `ccache`: 178 ms | **201 ms** (2.8x) | **3.1 ms** (181x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 203 ms | 77 ms | 209 ms | `sccache`: n/a | **81 ms** (2.6x) | **4.7 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5900 ms | 5834 ms | 5900 ms | Gradle `--build-cache`: 5491 ms | — | **3.6 ms** (1634x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 986 ms | 576 ms | 397 ms | `ccache`: 146 ms | **175 ms** (2.3x) | **3.9 ms** (103x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 256 ms | 115 ms | 253 ms | `sccache`: n/a | **80 ms** (3.1x) | **4.4 ms** (58x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4579 ms | 4371 ms | 4579 ms | Gradle `--build-cache`: 4125 ms | — | **3.6 ms** (1268x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 556 ms | 166 ms | 562 ms | `ccache`: 181 ms | **153 ms** (3.7x) | **1.1 ms** (497x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 199 ms | 79 ms | 199 ms | `sccache`: 185 ms | **60 ms** (3.3x) | **2.5 ms** (79x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5828 ms | 5580 ms | 5828 ms | Gradle `--build-cache`: 5081 ms | — | **1.5 ms** (3860x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 142 ms | 385 ms | `ccache`: 136 ms | **128 ms** (3.0x) | **1.0 ms** (401x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 237 ms | 105 ms | 234 ms | `sccache`: 215 ms | **55 ms** (4.3x) | **1.8 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5064 ms | 4963 ms | 5064 ms | Gradle `--build-cache`: 4670 ms | — | **1.1 ms** (4604x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 395 ms | 128 ms | 398 ms | `ccache`: 186 ms | **154 ms** (2.6x) | **1.1 ms** (355x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 315 ms | 134 ms | 328 ms | `sccache`: 377 ms | **204 ms** (1.6x) | **2.5 ms** (129x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 2980 ms | 2721 ms | 2980 ms | Gradle `--build-cache`: 2886 ms | — | **3.1 ms** (949x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2051 ms | 285 ms | 2064 ms | `ccache`: 382 ms | **2115 ms** (0.98x) | **6.7 ms** (310x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 497 ms | 224 ms | 491 ms | `sccache`: n/a | **205 ms** (2.4x) | **7.4 ms** (67x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7553 ms | 7343 ms | 7553 ms | Gradle `--build-cache`: 6856 ms | — | **12.1 ms** (626x) |

Total archived runs in [`history.json`](history.json): **27**.
