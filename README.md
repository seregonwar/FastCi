# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1161d44`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,893** (20x) | **20,284** (17x) | **1,318** (1.8x) MB/s | 439 MB/s | 90.9 -> **16.9 us** (5.4x) | 85.9 -> **7.5 ms** (**11x**) | 1x | 19.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,704** (25x) | **8,057** (8.1x) | **739** (1.22x) MB/s | 308 MB/s | 102.6 -> **18.1 us** (5.7x) | 141.7 -> **14.6 ms** (**9.7x**) | 1x | 67.6 MiB |
| **Linux x64 (GCC)** | ASM | **9,392** (21x) | **64,228** (17x) | **1,478** (2.0x) MB/s | 2,751 MB/s | 34.1 -> **5.0 us** (6.9x) | 10.5 -> **1.4 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,103** (48x) | **12,677** (4.3x) | **877** (1.27x) MB/s | 2,311 MB/s | 52.3 -> **8.2 us** (6.4x) | 16.0 -> **2.1 ms** (**7.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,838** (24x) | **13,841** (7.5x) | **1,039** (1.7x) MB/s | 775 MB/s | 58.6 -> **12.8 us** (4.6x) | 41.2 -> **6.7 ms** (**6.1x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,100** (21x) | **43,400** (13x) | **1,451** (2.0x) MB/s | 593 MB/s | 73.6 -> **22.5 us** (3.3x) | 526.6 -> **40.0 ms** (**13x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 36.6x -> 25.1x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 8.9ms -> 14.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,100 MB/s**, SSE2 `find_byte` **43,400 MB/s**, statcache **73.6 -> 22.5 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **526.6 ms** to **40.0 ms** (**13.2x faster**, saving **973.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 442 ms | 143 ms | 431 ms | `ccache`: 144 ms · `sccache`: 161 ms | **171 ms** (2.5x) | **3.8 ms** (113x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 176 ms | 66 ms | 173 ms | `sccache`: 172 ms | **69 ms** (2.5x) | **4.5 ms** (38x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4474 ms | 4392 ms | 4474 ms | Gradle `--build-cache`: 4142 ms | — | **3.8 ms** (1174x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 399 ms | 138 ms | 378 ms | `ccache`: 139 ms · `sccache`: 154 ms | **173 ms** (2.2x) | **5.1 ms** (74x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 237 ms | 109 ms | 237 ms | `sccache`: 213 ms | **77 ms** (3.1x) | **5.5 ms** (43x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5115 ms | 5014 ms | 5115 ms | Gradle `--build-cache`: 4762 ms | — | **4.6 ms** (1119x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 354 ms | 109 ms | 359 ms | `ccache`: 107 ms · `sccache`: 123 ms | **99 ms** (3.6x) | **0.8 ms** (427x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 155 ms | 56 ms | 154 ms | `sccache`: 129 ms | **38 ms** (4.1x) | **1.6 ms** (95x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4078 ms | 3746 ms | 4078 ms | Gradle `--build-cache`: 3506 ms | — | **0.8 ms** (4854x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 368 ms | 138 ms | 375 ms | `ccache`: 137 ms · `sccache`: 151 ms | **128 ms** (2.9x) | **1.2 ms** (313x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 233 ms | 105 ms | 234 ms | `sccache`: 209 ms | **51 ms** (4.6x) | **1.8 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5064 ms | 4909 ms | 5064 ms | Gradle `--build-cache`: 4626 ms | — | **1.2 ms** (4185x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 883 ms | 232 ms | 900 ms | `ccache`: 417 ms · `sccache`: 455 ms | **325 ms** (2.8x) | **3.3 ms** (275x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 775 ms | 222 ms | 552 ms | `sccache`: 749 ms | **260 ms** (2.1x) | **4.8 ms** (115x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6334 ms | 5159 ms | 6334 ms | Gradle `--build-cache`: 5531 ms | — | **4.0 ms** (1591x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1821 ms | 258 ms | 1615 ms | `ccache`: 313 ms · `sccache`: 738 ms | **244 ms** (6.6x) | **6.2 ms** (262x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 408 ms | 215 ms | 427 ms | `sccache`: 531 ms | **168 ms** (2.5x) | **6.4 ms** (66x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6177 ms | 6066 ms | 6177 ms | Gradle `--build-cache`: 5573 ms | — | **10.7 ms** (579x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **207**.
