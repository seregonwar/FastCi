# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1bdeed4`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,751** (20x) | **16,351** (16x) | **1,049** (1.8x) MB/s | 330 MB/s | 162.4 -> **21.3 us** (7.6x) | 110.6 -> **10.7 ms** (**10x**) | 1x | 22.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,144** (24x) | **7,974** (8.0x) | **736** (1.20x) MB/s | 301 MB/s | 168.5 -> **15.7 us** (11x) | 165.1 -> **13.0 ms** (**13x**) | 1x | 55.8 MiB |
| **Linux x64 (GCC)** | ASM | **9,579** (21x) | **64,176** (18x) | **1,482** (2.0x) MB/s | 2,768 MB/s | 32.8 -> **4.1 us** (8.1x) | 16.5 -> **1.4 ms** (**12x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,737** (48x) | **12,581** (4.0x) | **876** (1.25x) MB/s | 2,135 MB/s | 50.5 -> **6.2 us** (8.1x) | 26.3 -> **2.2 ms** (**12x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,445** (25x) | **15,645** (8.9x) | **949** (1.7x) MB/s | 1,306 MB/s | 66.3 -> **18.5 us** (3.6x) | 49.7 -> **7.3 ms** (**6.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,944** (21x) | **36,496** (13x) | **1,202** (2.0x) MB/s | 497 MB/s | 125.7 -> **52.1 us** (2.4x) | 436.3 -> **37.4 ms** (**12x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 33.7x -> 25.2x
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 26.4ms -> 37.4ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,944 MB/s**, SSE2 `find_byte` **36,496 MB/s**, statcache **125.7 -> 52.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **436.3 ms** to **37.4 ms** (**11.7x faster**, saving **797.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 880 ms | 169 ms | 576 ms | `ccache`: 175 ms | **411 ms** (1.40x) | **3.5 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 206 ms | 80 ms | 210 ms | `sccache`: n/a | **122 ms** (1.7x) | **4.7 ms** (45x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5611 ms | 5566 ms | 5611 ms | Gradle `--build-cache`: 5060 ms | — | **3.6 ms** (1546x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 670 ms | 251 ms | 393 ms | `ccache`: 142 ms | **303 ms** (1.30x) | **4.3 ms** (92x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 245 ms | 112 ms | 242 ms | `sccache`: n/a | **129 ms** (1.9x) | **5.3 ms** (46x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5659 ms | 5213 ms | 5659 ms | Gradle `--build-cache`: 4795 ms | — | **4.6 ms** (1230x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 347 ms | 103 ms | 348 ms | `ccache`: 144 ms | **111 ms** (3.1x) | **0.8 ms** (453x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 142 ms | 48 ms | 135 ms | `sccache`: 110 ms | **66 ms** (2.0x) | **1.6 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3993 ms | 3627 ms | 3993 ms | Gradle `--build-cache`: 3737 ms | — | **0.8 ms** (4870x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 377 ms | 146 ms | 398 ms | `ccache`: 144 ms | **145 ms** (2.7x) | **1.1 ms** (349x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 239 ms | 106 ms | 238 ms | `sccache`: 211 ms | **94 ms** (2.5x) | **1.9 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5101 ms | 4948 ms | 5101 ms | Gradle `--build-cache`: 4706 ms | — | **1.2 ms** (4216x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 828 ms | 204 ms | 783 ms | `ccache`: 293 ms | **416 ms** (1.9x) | **3.6 ms** (218x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 488 ms | 185 ms | 484 ms | `sccache`: 547 ms | **362 ms** (1.34x) | **3.6 ms** (134x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5570 ms | 5478 ms | 5570 ms | Gradle `--build-cache`: 5306 ms | — | **21.0 ms** (265x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2301 ms | 298 ms | 2264 ms | `ccache`: 435 ms | **2415 ms** (0.94x) | **10.7 ms** (211x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 516 ms | 235 ms | 515 ms | `sccache`: n/a | **343 ms** (1.5x) | **9.2 ms** (56x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 10925 ms | 10898 ms | 10925 ms | Gradle `--build-cache`: 10861 ms | — | **23.5 ms** (465x) |

Total archived runs in [`history.json`](history.json): **82**.
