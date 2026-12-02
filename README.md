# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e969131`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,951** (21x) | **15,384** (15x) | **1,043** (1.8x) MB/s | 333 MB/s | 170.7 -> **21.2 us** (8.1x) | 109.1 -> **10.5 ms** (**10x**) | 1x | 27.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,267** (24x) | **7,404** (7.3x) | **732** (1.24x) MB/s | 300 MB/s | 173.4 -> **16.0 us** (11x) | 159.6 -> **13.7 ms** (**12x**) | 1x | 50.4 MiB |
| **Linux x64 (GCC)** | ASM | **7,940** (21x) | **42,622** (17x) | **1,281** (2.2x) MB/s | 1,886 MB/s | 47.5 -> **11.1 us** (4.3x) | 21.7 -> **2.9 ms** (**7.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,967** (48x) | **12,615** (4.3x) | **876** (1.24x) MB/s | 2,483 MB/s | 50.4 -> **6.0 us** (8.5x) | 55.2 -> **2.9 ms** (**19x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,093** (21x) | **5,615** (5.2x) | **883** (1.6x) MB/s | 785 MB/s | 194.2 -> **37.3 us** (5.2x) | 49.6 -> **6.8 ms** (**7.3x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,168** (21x) | **44,659** (13x) | **1,474** (2.0x) MB/s | 614 MB/s | 77.4 -> **67.1 us** (1.15x) | 347.7 -> **26.4 ms** (**13x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.1ms -> 10.5ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,168 MB/s**, SSE2 `find_byte` **44,659 MB/s**, statcache **77.4 -> 67.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **347.7 ms** to **26.4 ms** (**13.2x faster**, saving **642.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 584 ms | 164 ms | 557 ms | `ccache`: 167 ms | **388 ms** (1.44x) | **3.4 ms** (163x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 204 ms | 78 ms | 203 ms | `sccache`: n/a | **79 ms** (2.6x) | **5.0 ms** (41x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5660 ms | 5363 ms | 5660 ms | Gradle `--build-cache`: 5303 ms | — | **3.6 ms** (1551x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 384 ms | 145 ms | 382 ms | `ccache`: 136 ms | **1035 ms** (0.37x) | **4.0 ms** (96x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 235 ms | 105 ms | 236 ms | `sccache`: n/a | **79 ms** (3.0x) | **5.6 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4995 ms | 5075 ms | 4995 ms | Gradle `--build-cache`: 4630 ms | — | **4.7 ms** (1072x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 558 ms | 160 ms | 554 ms | `ccache`: 164 ms | **183 ms** (3.0x) | **1.4 ms** (390x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 193 ms | 72 ms | 196 ms | `sccache`: 178 ms | **58 ms** (3.4x) | **2.4 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5781 ms | 5210 ms | 5781 ms | Gradle `--build-cache`: 4983 ms | — | **1.7 ms** (3361x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 1086 ms | 394 ms | 892 ms | `ccache`: 325 ms | **492 ms** (1.8x) | **1.5 ms** (611x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 491 ms | 184 ms | 522 ms | `sccache`: 493 ms | **144 ms** (3.6x) | **2.2 ms** (235x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 8165 ms | 7023 ms | 8165 ms | Gradle `--build-cache`: 5897 ms | — | **2.0 ms** (4124x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 956 ms | 258 ms | 1063 ms | `ccache`: 461 ms | **493 ms** (2.2x) | **6.5 ms** (164x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 642 ms | 176 ms | 499 ms | `sccache`: 536 ms | **298 ms** (1.7x) | **4.9 ms** (102x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 7590 ms | 6179 ms | 7590 ms | Gradle `--build-cache`: 5568 ms | — | **3.9 ms** (1951x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1605 ms | 255 ms | 1642 ms | `ccache`: 333 ms | **1673 ms** (0.98x) | **7.4 ms** (223x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 393 ms | 183 ms | 394 ms | `sccache`: n/a | **153 ms** (2.6x) | **6.2 ms** (64x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5957 ms | 5712 ms | 5957 ms | Gradle `--build-cache`: 5465 ms | — | **10.7 ms** (556x) |

Total archived runs in [`history.json`](history.json): **56**.
