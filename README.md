# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`bd2a956`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,673** (21x) | **33,520** (16x) | **1,340** (2.9x) MB/s | 679 MB/s | 75.8 -> **12.0 us** (6.3x) | 88.1 -> **6.2 ms** (**14x**) | 1x | 21.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,313** (24x) | **7,657** (7.8x) | **737** (1.22x) MB/s | 293 MB/s | 100.1 -> **18.7 us** (5.3x) | 143.8 -> **11.4 ms** (**13x**) | 1x | 48.8 MiB |
| **Linux x64 (GCC)** | ASM | **7,845** (21x) | **27,004** (15x) | **1,277** (2.2x) MB/s | 1,813 MB/s | 46.2 -> **9.5 us** (4.9x) | 20.5 -> **2.8 ms** (**7.2x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,624** (52x) | **16,464** (5.5x) | **1,011** (1.24x) MB/s | 2,955 MB/s | 43.3 -> **6.5 us** (6.7x) | 10.9 -> **1.2 ms** (**8.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,905** (21x) | **20,870** (6.5x) | **1,266** (1.6x) MB/s | 1,540 MB/s | 61.0 -> **11.2 us** (5.4x) | 21.2 -> **4.4 ms** (**4.8x**) | 10x | 2.8 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,081** (21x) | **43,956** (25x) | **1,462** (2.0x) MB/s | 606 MB/s | 73.7 -> **22.1 us** (3.3x) | 472.4 -> **37.2 ms** (**13x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,081 MB/s**, SSE2 `find_byte` **43,956 MB/s**, statcache **73.7 -> 22.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **472.4 ms** to **37.2 ms** (**12.7x faster**, saving **870.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 462 ms | 132 ms | 391 ms | `ccache`: 134 ms · `sccache`: 148 ms | **158 ms** (2.5x) | **2.4 ms** (166x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 173 ms | 64 ms | 174 ms | `sccache`: 170 ms | **121 ms** (1.44x) | **3.2 ms** (54x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 3917 ms | 3731 ms | 3917 ms | Gradle `--build-cache`: 3319 ms | — | **2.9 ms** (1351x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 430 ms | 142 ms | 381 ms | `ccache`: 137 ms · `sccache`: 157 ms | **177 ms** (2.2x) | **4.1 ms** (93x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 242 ms | 109 ms | 242 ms | `sccache`: 218 ms | **172 ms** (1.41x) | **4.5 ms** (54x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5199 ms | 5083 ms | 5199 ms | Gradle `--build-cache`: 4719 ms | — | **3.5 ms** (1477x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 567 ms | 169 ms | 583 ms | `ccache`: 166 ms · `sccache`: 186 ms | **156 ms** (3.7x) | **1.4 ms** (405x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 205 ms | 76 ms | 199 ms | `sccache`: 197 ms | **112 ms** (1.8x) | **2.4 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5719 ms | 5741 ms | 5719 ms | Gradle `--build-cache`: 4955 ms | — | **1.7 ms** (3424x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 256 ms | 94 ms | 334 ms | `ccache`: 88 ms · `sccache`: 98 ms | **83 ms** (4.0x) | **0.9 ms** (384x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 168 ms | 76 ms | 167 ms | `sccache`: 155 ms | **134 ms** (1.24x) | **1.3 ms** (130x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 2990 ms | 2891 ms | 2990 ms | Gradle `--build-cache`: 2639 ms | — | **0.8 ms** (3603x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 351 ms | 122 ms | 345 ms | `ccache`: 176 ms · `sccache`: 147 ms | **139 ms** (2.5x) | **1.7 ms** (207x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 311 ms | 117 ms | 287 ms | `sccache`: 273 ms | **220 ms** (1.30x) | **1.9 ms** (152x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3335 ms | 2971 ms | 3335 ms | Gradle `--build-cache`: 2817 ms | — | **2.5 ms** (1345x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1650 ms | 241 ms | 1599 ms | `ccache`: 569 ms · `sccache`: 1104 ms | **268 ms** (6.0x) | **6.3 ms** (255x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 425 ms | 196 ms | 407 ms | `sccache`: 583 ms | **385 ms** (1.06x) | **6.2 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6193 ms | 6014 ms | 6193 ms | Gradle `--build-cache`: 5875 ms | — | **10.5 ms** (590x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **145**.
