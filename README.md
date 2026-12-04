# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`1ede7f9`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,951** (21x) | **16,191** (16x) | **1,043** (1.8x) MB/s | 331 MB/s | 161.2 -> **15.6 us** (10x) | 100.9 -> **9.7 ms** (**10x**) | 1x | 22.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,340** (24x) | **7,874** (8.0x) | **734** (1.19x) MB/s | 302 MB/s | 183.5 -> **10.4 us** (18x) | 146.2 -> **13.5 ms** (**11x**) | 1x | 50.6 MiB |
| **Linux x64 (GCC)** | ASM | **7,962** (21x) | **41,196** (14x) | **1,266** (2.2x) MB/s | 1,825 MB/s | 44.7 -> **7.2 us** (6.2x) | 19.1 -> **2.8 ms** (**6.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,221** (49x) | **12,603** (4.3x) | **879** (1.24x) MB/s | 2,402 MB/s | 47.8 -> **4.1 us** (12x) | 17.2 -> **1.9 ms** (**8.9x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,440** (26x) | **15,209** (5.5x) | **948** (1.5x) MB/s | 730 MB/s | 61.7 -> **10.6 us** (5.8x) | 50.5 -> **8.7 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,524** (21x) | **64,725** (21x) | **1,350** (3.0x) MB/s | 717 MB/s | 66.0 -> **15.0 us** (4.4x) | 349.2 -> **26.1 ms** (**13x**) | 2x | 5.7 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.9ms -> 9.7ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 6.2ms -> 8.7ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,524 MB/s**, SSE2 `find_byte` **64,725 MB/s**, statcache **66.0 -> 15.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **349.2 ms** to **26.1 ms** (**13.4x faster**, saving **646.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 569 ms | 163 ms | 558 ms | `ccache`: 166 ms · `sccache`: 186 ms | **200 ms** (2.8x) | **3.1 ms** (179x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 206 ms | 79 ms | 208 ms | `sccache`: 201 ms | **140 ms** (1.48x) | **4.7 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5741 ms | 5416 ms | 5741 ms | Gradle `--build-cache`: 4844 ms | — | **3.5 ms** (1645x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 387 ms | 141 ms | 383 ms | `ccache`: 149 ms · `sccache`: 151 ms | **184 ms** (2.1x) | **4.1 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 251 ms | 125 ms | 256 ms | `sccache`: 235 ms | **175 ms** (1.46x) | **5.0 ms** (51x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5219 ms | 5136 ms | 5219 ms | Gradle `--build-cache`: 4762 ms | — | **4.4 ms** (1189x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 541 ms | 156 ms | 548 ms | `ccache`: 158 ms · `sccache`: 179 ms | **152 ms** (3.6x) | **1.6 ms** (351x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 194 ms | 72 ms | 193 ms | `sccache`: 179 ms | **106 ms** (1.8x) | **2.5 ms** (76x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5559 ms | 5417 ms | 5559 ms | Gradle `--build-cache`: 4854 ms | — | **1.6 ms** (3369x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 379 ms | 156 ms | 353 ms | `ccache`: 123 ms · `sccache`: 141 ms | **115 ms** (3.1x) | **1.2 ms** (292x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 218 ms | 120 ms | 211 ms | `sccache`: 186 ms | **123 ms** (1.7x) | **1.8 ms** (115x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4552 ms | 4615 ms | 4552 ms | Gradle `--build-cache`: 4227 ms | — | **1.1 ms** (4101x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 858 ms | 177 ms | 760 ms | `ccache`: 262 ms · `sccache`: 294 ms | **267 ms** (2.8x) | **2.4 ms** (314x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 475 ms | 210 ms | 410 ms | `sccache`: 466 ms | **370 ms** (1.11x) | **2.5 ms** (168x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5204 ms | 4598 ms | 5204 ms | Gradle `--build-cache`: 4697 ms | — | **3.0 ms** (1740x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1320 ms | 193 ms | 1355 ms | `ccache`: 316 ms · `sccache`: 975 ms | **224 ms** (6.0x) | **4.7 ms** (286x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 385 ms | 166 ms | 384 ms | `sccache`: 557 ms | **290 ms** (1.32x) | **5.1 ms** (75x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 5025 ms | 4816 ms | 5025 ms | Gradle `--build-cache`: 4654 ms | — | **11.5 ms** (437x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **131**.
