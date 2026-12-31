# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`55cc5f0`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **11,131** (21x) | **33,427** (16x) | **1,405** (3.0x) MB/s | 716 MB/s | 70.8 -> **12.4 us** (5.7x) | 71.6 -> **5.4 ms** (**13x**) | 1x | 18.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **14,213** (38x) | **12,058** (8.2x) | **928** (1.16x) MB/s | 447 MB/s | 75.0 -> **10.3 us** (7.3x) | 95.6 -> **7.8 ms** (**12x**) | 1x | 54.5 MiB |
| **Linux x64 (GCC)** | ASM | **7,335** (21x) | **40,679** (14x) | **1,132** (2.0x) MB/s | 2,071 MB/s | 43.8 -> **6.5 us** (6.7x) | 18.1 -> **1.9 ms** (**9.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,174** (48x) | **12,611** (4.1x) | **879** (1.25x) MB/s | 2,367 MB/s | 52.7 -> **8.4 us** (6.3x) | 16.8 -> **2.0 ms** (**8.3x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,408** (22x) | **15,404** (8.6x) | **862** (1.6x) MB/s | 634 MB/s | 104.4 -> **40.5 us** (2.6x) | 73.4 -> **7.3 ms** (**10.0x**) | 10x | 2.4 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,161** (21x) | **44,910** (16x) | **1,443** (2.0x) MB/s | 615 MB/s | 71.7 -> **21.8 us** (3.3x) | 426.5 -> **30.5 ms** (**14x**) | 2x | 5.2 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.8x
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.0ms -> 7.3ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,161 MB/s**, SSE2 `find_byte` **44,910 MB/s**, statcache **71.7 -> 21.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **426.5 ms** to **30.5 ms** (**14.0x faster**, saving **792.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 424 ms | 123 ms | 358 ms | `ccache`: 117 ms · `sccache`: 133 ms | **143 ms** (2.5x) | **2.7 ms** (132x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 157 ms | 61 ms | 162 ms | `sccache`: 148 ms | **62 ms** (2.6x) | **3.0 ms** (55x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3420 ms | 3361 ms | 3420 ms | Gradle `--build-cache`: 3180 ms | — | **2.5 ms** (1341x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 264 ms | 80 ms | 236 ms | `ccache`: 78 ms · `sccache`: 88 ms | **101 ms** (2.3x) | **3.6 ms** (65x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 150 ms | 141 ms | 146 ms | `sccache`: 129 ms | **48 ms** (3.0x) | **3.1 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2603 ms | 2492 ms | 2603 ms | Gradle `--build-cache`: 2358 ms | — | **2.4 ms** (1067x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 505 ms | 138 ms | 498 ms | `ccache`: 136 ms · `sccache`: 155 ms | **128 ms** (3.9x) | **1.1 ms** (437x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 193 ms | 71 ms | 193 ms | `sccache`: 171 ms | **51 ms** (3.8x) | **2.1 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5137 ms | 5151 ms | 5137 ms | Gradle `--build-cache`: 4921 ms | — | **1.1 ms** (4546x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 371 ms | 135 ms | 375 ms | `ccache`: 132 ms · `sccache`: 151 ms | **125 ms** (3.0x) | **1.2 ms** (310x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 236 ms | 105 ms | 235 ms | `sccache`: 208 ms | **49 ms** (4.8x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4946 ms | 4834 ms | 4946 ms | Gradle `--build-cache`: 4594 ms | — | **1.2 ms** (4156x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1022 ms | 278 ms | 941 ms | `ccache`: 462 ms · `sccache`: 311 ms | **308 ms** (3.1x) | **2.3 ms** (413x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 493 ms | 181 ms | 493 ms | `sccache`: 421 ms | **186 ms** (2.7x) | **2.6 ms** (193x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4350 ms | 4534 ms | 4350 ms | Gradle `--build-cache`: 4278 ms | — | **3.2 ms** (1368x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1609 ms | 212 ms | 1574 ms | `ccache`: 302 ms · `sccache`: 755 ms | **243 ms** (6.5x) | **5.9 ms** (267x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 412 ms | 186 ms | 403 ms | `sccache`: 503 ms | **164 ms** (2.5x) | **5.9 ms** (68x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6007 ms | 5856 ms | 6007 ms | Gradle `--build-cache`: 5473 ms | — | **10.3 ms** (583x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **189**.
