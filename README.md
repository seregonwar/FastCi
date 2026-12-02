# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`bf1a067`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,917** (21x) | **14,015** (14x) | **1,048** (1.8x) MB/s | 346 MB/s | 163.4 -> **21.1 us** (7.7x) | 115.5 -> **10.0 ms** (**12x**) | 1x | 21.7 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,268** (24x) | **7,495** (7.6x) | **732** (1.25x) MB/s | 308 MB/s | 176.5 -> **16.7 us** (11x) | 175.0 -> **13.7 ms** (**13x**) | 1x | 59.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,835** (20x) | **46,167** (13x) | **1,523** (2.1x) MB/s | 2,282 MB/s | 43.5 -> **10.7 us** (4.1x) | 22.6 -> **2.3 ms** (**9.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,667** (47x) | **12,561** (4.0x) | **870** (1.23x) MB/s | 2,078 MB/s | 51.1 -> **6.4 us** (8.0x) | 33.2 -> **2.5 ms** (**13x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,075** (26x) | **14,252** (5.4x) | **1,044** (1.6x) MB/s | 1,403 MB/s | 63.6 -> **14.9 us** (4.3x) | 28.1 -> **5.6 ms** (**5.0x**) | 10x | 2.9 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,043** (21x) | **25,924** (9.0x) | **1,216** (2.0x) MB/s | 452 MB/s | 148.7 -> **59.2 us** (2.5x) | 434.7 -> **38.0 ms** (**11x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 25.7ms -> 38.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,043 MB/s**, SSE2 `find_byte` **25,924 MB/s**, statcache **148.7 -> 59.2 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **434.7 ms** to **38.0 ms** (**11.4x faster**, saving **793.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 562 ms | 159 ms | 550 ms | `ccache`: 162 ms · `sccache`: 187 ms | **376 ms** (1.46x) | **3.4 ms** (164x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 198 ms | 75 ms | 197 ms | `sccache`: 184 ms | **116 ms** (1.7x) | **4.6 ms** (43x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5517 ms | 5484 ms | 5517 ms | Gradle `--build-cache`: 5005 ms | — | **3.6 ms** (1545x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 397 ms | 148 ms | 396 ms | `ccache`: 141 ms · `sccache`: 162 ms | **312 ms** (1.27x) | **4.8 ms** (83x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 250 ms | 112 ms | 250 ms | `sccache`: 224 ms | **152 ms** (1.6x) | **5.9 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5509 ms | 5358 ms | 5509 ms | Gradle `--build-cache`: 4964 ms | — | **4.2 ms** (1324x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 459 ms | 148 ms | 445 ms | `ccache`: 154 ms · `sccache`: 171 ms | **163 ms** (2.7x) | **1.2 ms** (359x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 182 ms | 69 ms | 188 ms | `sccache`: 175 ms | **84 ms** (2.2x) | **2.1 ms** (88x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4644 ms | 4420 ms | 4644 ms | Gradle `--build-cache`: 3973 ms | — | **1.6 ms** (2977x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 402 ms | 148 ms | 401 ms | `ccache`: 146 ms · `sccache`: 169 ms | **152 ms** (2.6x) | **1.2 ms** (326x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 253 ms | 115 ms | 251 ms | `sccache`: 229 ms | **91 ms** (2.8x) | **1.9 ms** (135x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5556 ms | 5468 ms | 5556 ms | Gradle `--build-cache`: 5123 ms | — | **1.2 ms** (4592x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 355 ms | 128 ms | 388 ms | `ccache`: 212 ms · `sccache`: 188 ms | **234 ms** (1.7x) | **1.7 ms** (224x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 340 ms | 148 ms | 379 ms | `sccache`: 389 ms | **410 ms** (0.92x) | **2.1 ms** (176x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3548 ms | 3282 ms | 3548 ms | Gradle `--build-cache`: 2894 ms | — | **2.5 ms** (1391x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2397 ms | 285 ms | 2280 ms | `ccache`: 416 ms · `sccache`: 1531 ms | **468 ms** (4.9x) | **10.7 ms** (212x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 525 ms | 244 ms | 600 ms | `sccache`: 789 ms | **322 ms** (1.9x) | **9.7 ms** (62x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8263 ms | 8240 ms | 8263 ms | Gradle `--build-cache`: 7736 ms | — | **16.6 ms** (498x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **106**.
