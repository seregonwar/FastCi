# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`0376521`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,506** (26x) | **22,453** (18x) | **1,301** (1.8x) MB/s | 501 MB/s | 68.9 -> **8.4 us** (8.2x) | 61.0 -> **5.1 ms** (**12x**) | 1x | 20.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,460** (24x) | **7,824** (8.0x) | **734** (1.20x) MB/s | 284 MB/s | 97.9 -> **16.8 us** (5.8x) | 135.0 -> **12.2 ms** (**11x**) | 1x | 53.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,444** (21x) | **64,230** (17x) | **1,475** (2.0x) MB/s | 2,640 MB/s | 33.6 -> **4.8 us** (7.0x) | 10.6 -> **1.4 ms** (**7.9x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,213** (46x) | **12,547** (4.0x) | **872** (1.24x) MB/s | 2,392 MB/s | 51.7 -> **8.3 us** (6.3x) | 18.9 -> **2.0 ms** (**9.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,706** (22x) | **12,973** (5.5x) | **816** (1.23x) MB/s | 582 MB/s | 154.9 -> **39.0 us** (4.0x) | 50.2 -> **11.4 ms** (**4.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,361** (18x) | **37,879** (27x) | **1,084** (1.9x) MB/s | 469 MB/s | 88.5 -> **23.1 us** (3.8x) | 497.8 -> **34.9 ms** (**14x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 37.7x -> 24.3x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 8.3ms -> 12.2ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 6.9ms -> 11.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.3ms -> 34.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,361 MB/s**, SSE2 `find_byte` **37,879 MB/s**, statcache **88.5 -> 23.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **497.8 ms** to **34.9 ms** (**14.3x faster**, saving **925.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 493 ms | 99 ms | 344 ms | `ccache`: 102 ms · `sccache`: 117 ms | **119 ms** (2.9x) | **2.2 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 146 ms | 53 ms | 145 ms | `sccache`: 119 ms | **93 ms** (1.6x) | **3.4 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3737 ms | 3911 ms | 3737 ms | Gradle `--build-cache`: 3904 ms | — | **2.3 ms** (1632x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 383 ms | 142 ms | 373 ms | `ccache`: 134 ms · `sccache`: 156 ms | **177 ms** (2.1x) | **4.8 ms** (78x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 239 ms | 109 ms | 240 ms | `sccache`: 206 ms | **166 ms** (1.45x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5071 ms | 4965 ms | 5071 ms | Gradle `--build-cache`: 4561 ms | — | **4.0 ms** (1252x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 108 ms | 357 ms | `ccache`: 110 ms · `sccache`: 122 ms | **101 ms** (3.5x) | **0.9 ms** (410x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 158 ms | 57 ms | 156 ms | `sccache`: 139 ms | **82 ms** (1.9x) | **1.6 ms** (95x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4350 ms | 4033 ms | 4350 ms | Gradle `--build-cache`: 3507 ms | — | **0.9 ms** (4943x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 373 ms | 141 ms | 377 ms | `ccache`: 137 ms · `sccache`: 157 ms | **128 ms** (3.0x) | **1.2 ms** (325x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 229 ms | 105 ms | 232 ms | `sccache`: 200 ms | **129 ms** (1.8x) | **1.7 ms** (134x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4945 ms | 4838 ms | 4945 ms | Gradle `--build-cache`: 4441 ms | — | **1.2 ms** (4156x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1035 ms | 232 ms | 739 ms | `ccache`: 371 ms · `sccache`: 546 ms | **291 ms** (2.5x) | **4.4 ms** (170x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 706 ms | 189 ms | 431 ms | `sccache`: 583 ms | **400 ms** (1.08x) | **6.9 ms** (62x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5624 ms | 8420 ms | 5624 ms | Gradle `--build-cache`: 4267 ms | — | **3.3 ms** (1715x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2131 ms | 291 ms | 2084 ms | `ccache`: 391 ms · `sccache`: 1430 ms | **346 ms** (6.0x) | **7.3 ms** (286x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 567 ms | 258 ms | 543 ms | `sccache`: 808 ms | **412 ms** (1.32x) | **6.9 ms** (79x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8143 ms | 8091 ms | 8143 ms | Gradle `--build-cache`: 7751 ms | — | **11.6 ms** (703x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **154**.
