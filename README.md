# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`8367adc`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,847** (21x) | **15,990** (16x) | **1,041** (1.8x) MB/s | 314 MB/s | 107.5 -> **17.5 us** (6.1x) | 105.9 -> **7.9 ms** (**13x**) | 1x | 15.9 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,484** (25x) | **7,796** (7.8x) | **734** (1.19x) MB/s | 296 MB/s | 120.2 -> **23.3 us** (5.2x) | 144.6 -> **12.1 ms** (**12x**) | 1x | 51.2 MiB |
| **Linux x64 (GCC)** | ASM | **7,319** (21x) | **41,008** (16x) | **1,111** (2.0x) MB/s | 2,046 MB/s | 43.8 -> **6.5 us** (6.7x) | 18.5 -> **2.0 ms** (**9.4x**) | 1x | 14.0 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,719** (47x) | **12,600** (4.0x) | **870** (1.23x) MB/s | 2,369 MB/s | 51.4 -> **8.2 us** (6.3x) | 14.3 -> **1.9 ms** (**7.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,486** (22x) | **17,316** (6.3x) | **1,186** (1.6x) MB/s | 832 MB/s | 91.4 -> **12.7 us** (7.2x) | 33.2 -> **6.1 ms** (**5.4x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,286** (18x) | **39,630** (14x) | **1,073** (1.9x) MB/s | 464 MB/s | 88.8 -> **25.4 us** (3.5x) | 475.5 -> **36.7 ms** (**13x**) | 2x | 5.3 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,286 MB/s**, SSE2 `find_byte` **39,630 MB/s**, statcache **88.8 -> 25.4 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **475.5 ms** to **36.7 ms** (**13.0x faster**, saving **877.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 617 ms | 173 ms | 585 ms | `ccache`: 181 ms · `sccache`: 201 ms | **210 ms** (2.8x) | **3.4 ms** (170x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 220 ms | 85 ms | 229 ms | `sccache`: 207 ms | **87 ms** (2.6x) | **4.4 ms** (52x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 6279 ms | 6085 ms | 6279 ms | Gradle `--build-cache`: 5870 ms | — | **3.9 ms** (1610x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 527 ms | 137 ms | 379 ms | `ccache`: 140 ms · `sccache`: 161 ms | **172 ms** (2.2x) | **4.0 ms** (94x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 239 ms | 108 ms | 254 ms | `sccache`: 218 ms | **78 ms** (3.3x) | **5.4 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5168 ms | 5038 ms | 5168 ms | Gradle `--build-cache`: 4773 ms | — | **3.6 ms** (1416x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 487 ms | 136 ms | 485 ms | `ccache`: 141 ms · `sccache`: 150 ms | **129 ms** (3.8x) | **1.1 ms** (433x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 187 ms | 66 ms | 184 ms | `sccache`: 158 ms | **49 ms** (3.8x) | **2.1 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5296 ms | 5204 ms | 5296 ms | Gradle `--build-cache`: 4731 ms | — | **1.2 ms** (4414x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 370 ms | 138 ms | 367 ms | `ccache`: 134 ms · `sccache`: 150 ms | **124 ms** (3.0x) | **1.2 ms** (306x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 103 ms | 233 ms | `sccache`: 210 ms | **50 ms** (4.6x) | **1.8 ms** (129x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4939 ms | 5020 ms | 4939 ms | Gradle `--build-cache`: 4634 ms | — | **1.2 ms** (4116x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 963 ms | 243 ms | 932 ms | `ccache`: 358 ms · `sccache`: 249 ms | **213 ms** (4.4x) | **5.5 ms** (169x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 608 ms | 196 ms | 523 ms | `sccache`: 860 ms | **284 ms** (1.8x) | **4.4 ms** (118x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6330 ms | 4775 ms | 6330 ms | Gradle `--build-cache`: 5369 ms | — | **2.7 ms** (2353x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2206 ms | 350 ms | 2160 ms | `ccache`: 380 ms · `sccache`: 970 ms | **318 ms** (6.8x) | **7.5 ms** (287x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 538 ms | 241 ms | 543 ms | `sccache`: 680 ms | **232 ms** (2.3x) | **7.1 ms** (77x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8196 ms | 8017 ms | 8196 ms | Gradle `--build-cache`: 7562 ms | — | **11.4 ms** (719x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **171**.
