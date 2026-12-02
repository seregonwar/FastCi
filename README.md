# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`3c733cf`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,372** (20x) | **32,772** (16x) | **1,346** (3.0x) MB/s | 656 MB/s | 101.1 -> **15.0 us** (6.7x) | 96.7 -> **7.2 ms** (**13x**) | 1x | 24.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,260** (24x) | **7,937** (8.0x) | **737** (1.21x) MB/s | 349 MB/s | 177.3 -> **15.0 us** (12x) | 149.7 -> **11.8 ms** (**13x**) | 1x | 55.4 MiB |
| **Linux x64 (GCC)** | ASM | **9,451** (21x) | **64,173** (17x) | **1,478** (2.0x) MB/s | 2,701 MB/s | 32.4 -> **4.4 us** (7.4x) | 19.1 -> **1.4 ms** (**14x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,246** (46x) | **12,611** (4.3x) | **873** (1.23x) MB/s | 2,152 MB/s | 50.7 -> **6.5 us** (7.8x) | 30.5 -> **2.2 ms** (**14x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,198** (22x) | **16,043** (8.0x) | **1,073** (1.8x) MB/s | 445 MB/s | 137.0 -> **25.3 us** (5.4x) | 128.7 -> **9.8 ms** (**13x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,890** (21x) | **24,845** (17x) | **1,220** (2.1x) MB/s | 488 MB/s | 128.1 -> **54.3 us** (2.4x) | 462.8 -> **44.7 ms** (**10x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.5x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,890 MB/s**, SSE2 `find_byte` **24,845 MB/s**, statcache **128.1 -> 54.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **462.8 ms** to **44.7 ms** (**10.4x faster**, saving **836.3 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 553 ms | 125 ms | 378 ms | `ccache`: 128 ms · `sccache`: 139 ms | **252 ms** (1.50x) | **2.5 ms** (152x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 171 ms | 64 ms | 162 ms | `sccache`: 165 ms | **104 ms** (1.6x) | **3.3 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3960 ms | 3790 ms | 3960 ms | Gradle `--build-cache`: 3534 ms | — | **2.9 ms** (1370x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 373 ms | 139 ms | 370 ms | `ccache`: 134 ms · `sccache`: 155 ms | **292 ms** (1.27x) | **4.3 ms** (86x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 234 ms | 108 ms | 231 ms | `sccache`: 208 ms | **132 ms** (1.8x) | **4.8 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5057 ms | 5016 ms | 5057 ms | Gradle `--build-cache`: 4623 ms | — | **4.0 ms** (1267x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 355 ms | 109 ms | 352 ms | `ccache`: 107 ms · `sccache`: 125 ms | **113 ms** (3.1x) | **0.8 ms** (458x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 147 ms | 53 ms | 142 ms | `sccache`: 126 ms | **69 ms** (2.1x) | **1.6 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3822 ms | 3953 ms | 3822 ms | Gradle `--build-cache`: 3791 ms | — | **0.8 ms** (4604x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 413 ms | 154 ms | 416 ms | `ccache`: 147 ms · `sccache`: 165 ms | **150 ms** (2.8x) | **1.2 ms** (338x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 255 ms | 111 ms | 253 ms | `sccache`: 231 ms | **122 ms** (2.1x) | **2.0 ms** (126x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5508 ms | 5341 ms | 5508 ms | Gradle `--build-cache`: 4921 ms | — | **1.3 ms** (4303x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 828 ms | 166 ms | 768 ms | `ccache`: 343 ms · `sccache`: 289 ms | **370 ms** (2.1x) | **2.8 ms** (276x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 574 ms | 170 ms | 487 ms | `sccache`: 530 ms | **372 ms** (1.31x) | **3.0 ms** (163x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5502 ms | 5368 ms | 5502 ms | Gradle `--build-cache`: 4531 ms | — | **3.0 ms** (1810x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2271 ms | 283 ms | 2315 ms | `ccache`: 447 ms · `sccache`: 1495 ms | **466 ms** (5.0x) | **10.7 ms** (216x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 520 ms | 247 ms | 528 ms | `sccache`: 749 ms | **323 ms** (1.6x) | **9.1 ms** (58x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8376 ms | 8021 ms | 8376 ms | Gradle `--build-cache`: 7527 ms | — | **16.7 ms** (501x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **108**.
