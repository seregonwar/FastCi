# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`dc02bd2`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,503** (26x) | **22,034** (18x) | **1,293** (1.8x) MB/s | 488 MB/s | 86.4 -> **0.9 us** (97x) | 78.2 -> **6.9 ms** (**11x**) | 1x | 20.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,251** (24x) | **7,705** (8.0x) | **739** (1.21x) MB/s | 317 MB/s | 150.8 -> **1.2 us** (122x) | 154.5 -> **13.2 ms** (**12x**) | 1x | 52.1 MiB |
| **Linux x64 (GCC)** | ASM | **8,907** (20x) | **46,325** (14x) | **1,534** (2.1x) MB/s | 2,331 MB/s | 33.5 -> **1.2 us** (28x) | 29.2 -> **2.2 ms** (**13x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,763** (47x) | **12,584** (4.3x) | **878** (1.24x) MB/s | 2,281 MB/s | 44.5 -> **0.7 us** (60x) | 24.3 -> **2.0 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,216** (24x) | **16,416** (6.3x) | **1,167** (1.6x) MB/s | 975 MB/s | 45.8 -> **1.0 us** (45x) | 29.1 -> **5.4 ms** (**5.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,947** (21x) | **36,878** (14x) | **1,216** (2.1x) MB/s | 456 MB/s | 110.1 -> **7.1 us** (16x) | 400.5 -> **44.6 ms** (**9.0x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,947 MB/s**, SSE2 `find_byte` **36,878 MB/s**, statcache **110.1 -> 7.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **400.5 ms** to **44.6 ms** (**9.0x faster**, saving **711.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 677 ms | 96 ms | 402 ms | `ccache`: 110 ms | **112 ms** (3.6x) | **2.1 ms** (190x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 144 ms | 52 ms | 137 ms | `sccache`: n/a | **61 ms** (2.2x) | **3.3 ms** (42x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3976 ms | 3869 ms | 3976 ms | Gradle `--build-cache`: 3717 ms | — | **2.0 ms** (2018x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 403 ms | 144 ms | 382 ms | `ccache`: 139 ms | **177 ms** (2.2x) | **3.9 ms** (98x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 239 ms | 108 ms | 243 ms | `sccache`: n/a | **80 ms** (3.1x) | **4.6 ms** (53x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5507 ms | 5222 ms | 5507 ms | Gradle `--build-cache`: 4836 ms | — | **5.1 ms** (1082x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 431 ms | 145 ms | 437 ms | `ccache`: 144 ms | **133 ms** (3.3x) | **1.0 ms** (450x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 173 ms | 66 ms | 172 ms | `sccache`: 160 ms | **54 ms** (3.2x) | **2.0 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4318 ms | 4086 ms | 4318 ms | Gradle `--build-cache`: 3755 ms | — | **1.3 ms** (3271x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 394 ms | 148 ms | 386 ms | `ccache`: 161 ms | **127 ms** (3.0x) | **1.0 ms** (389x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 241 ms | 104 ms | 235 ms | `sccache`: 215 ms | **56 ms** (4.2x) | **1.9 ms** (124x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5211 ms | 5160 ms | 5211 ms | Gradle `--build-cache`: 4942 ms | — | **1.1 ms** (4532x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 632 ms | 161 ms | 622 ms | `ccache`: 264 ms | **212 ms** (2.9x) | **1.4 ms** (438x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 409 ms | 161 ms | 406 ms | `sccache`: 458 ms | **177 ms** (2.3x) | **2.5 ms** (165x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4733 ms | 4232 ms | 4733 ms | Gradle `--build-cache`: 3641 ms | — | **2.7 ms** (1760x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2309 ms | 310 ms | 2367 ms | `ccache`: 446 ms | **2467 ms** (0.96x) | **7.8 ms** (303x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 543 ms | 241 ms | 531 ms | `sccache`: n/a | **209 ms** (2.5x) | **8.8 ms** (60x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8602 ms | 8204 ms | 8602 ms | Gradle `--build-cache`: 7694 ms | — | **15.0 ms** (574x) |

Total archived runs in [`history.json`](history.json): **26**.
