# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`37d49e5`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,994** (21x) | **20,430** (18x) | **1,223** (1.7x) MB/s | 449 MB/s | 86.9 -> **15.1 us** (5.7x) | 73.0 -> **6.3 ms** (**11x**) | 1x | 18.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,592** (25x) | **7,928** (8.3x) | **738** (1.23x) MB/s | 308 MB/s | 95.1 -> **16.4 us** (5.8x) | 131.0 -> **11.1 ms** (**12x**) | 1x | 52.7 MiB |
| **Linux x64 (GCC)** | ASM | **9,608** (21x) | **64,172** (18x) | **1,476** (2.0x) MB/s | 2,762 MB/s | 35.2 -> **6.5 us** (5.4x) | 10.4 -> **1.4 ms** (**7.7x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,901** (53x) | **16,504** (5.5x) | **1,011** (1.25x) MB/s | 2,860 MB/s | 43.1 -> **6.4 us** (6.7x) | 10.2 -> **1.2 ms** (**8.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,362** (23x) | **16,667** (6.3x) | **1,090** (1.47x) MB/s | 969 MB/s | 55.6 -> **12.4 us** (4.5x) | 49.7 -> **7.9 ms** (**6.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,069** (21x) | **43,620** (13x) | **1,464** (2.0x) MB/s | 576 MB/s | 75.0 -> **22.1 us** (3.4x) | 654.4 -> **36.4 ms** (**18x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 25.8x -> 20.6x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,069 MB/s**, SSE2 `find_byte` **43,620 MB/s**, statcache **75.0 -> 22.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **654.4 ms** to **36.4 ms** (**18.0x faster**, saving **1236.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 736 ms | 142 ms | 439 ms | `ccache`: 144 ms · `sccache`: 159 ms | **169 ms** (2.6x) | **3.3 ms** (134x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 173 ms | 67 ms | 175 ms | `sccache`: 164 ms | **68 ms** (2.6x) | **3.6 ms** (49x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4492 ms | 4364 ms | 4492 ms | Gradle `--build-cache`: 3904 ms | — | **3.1 ms** (1449x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 347 ms | 129 ms | 342 ms | `ccache`: 126 ms · `sccache`: 141 ms | **154 ms** (2.2x) | **3.6 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 208 ms | 92 ms | 203 ms | `sccache`: 182 ms | **67 ms** (3.0x) | **4.1 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4454 ms | 4422 ms | 4454 ms | Gradle `--build-cache`: 4050 ms | — | **3.4 ms** (1302x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 346 ms | 98 ms | 343 ms | `ccache`: 128 ms · `sccache`: 111 ms | **92 ms** (3.7x) | **0.9 ms** (390x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 140 ms | 47 ms | 130 ms | `sccache`: 114 ms | **34 ms** (3.8x) | **1.6 ms** (83x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3998 ms | 3985 ms | 3998 ms | Gradle `--build-cache`: 3449 ms | — | **0.8 ms** (4936x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 251 ms | 87 ms | 250 ms | `ccache`: 83 ms · `sccache`: 94 ms | **76 ms** (3.3x) | **0.8 ms** (298x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 161 ms | 74 ms | 161 ms | `sccache`: 140 ms | **32 ms** (5.0x) | **1.3 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2661 ms | 2605 ms | 2661 ms | Gradle `--build-cache`: 2492 ms | — | **0.8 ms** (3245x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1005 ms | 206 ms | 911 ms | `ccache`: 397 ms · `sccache`: 349 ms | **243 ms** (3.7x) | **2.7 ms** (336x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 686 ms | 230 ms | 599 ms | `sccache`: 646 ms | **306 ms** (2.0x) | **6.7 ms** (90x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9084 ms | 7720 ms | 9084 ms | Gradle `--build-cache`: 7069 ms | — | **3.2 ms** (2804x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1762 ms | 238 ms | 1726 ms | `ccache`: 385 ms · `sccache`: 806 ms | **260 ms** (6.6x) | **6.2 ms** (277x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 434 ms | 185 ms | 422 ms | `sccache`: 553 ms | **187 ms** (2.3x) | **6.4 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6213 ms | 6105 ms | 6213 ms | Gradle `--build-cache`: 5622 ms | — | **10.8 ms** (578x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **163**.
