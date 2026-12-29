# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`ca5f875`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,313** (26x) | **16,250** (17x) | **1,009** (1.9x) MB/s | 368 MB/s | 97.4 -> **11.8 us** (8.2x) | 81.3 -> **7.1 ms** (**11x**) | 1x | 18.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,446** (24x) | **7,961** (8.2x) | **737** (1.27x) MB/s | 317 MB/s | 98.9 -> **16.0 us** (6.2x) | 131.2 -> **10.5 ms** (**13x**) | 1x | 40.2 MiB |
| **Linux x64 (GCC)** | ASM | **7,871** (21x) | **38,495** (13x) | **1,248** (2.1x) MB/s | 1,858 MB/s | 46.7 -> **9.3 us** (5.0x) | 18.9 -> **2.8 ms** (**6.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,383** (47x) | **12,690** (4.1x) | **875** (1.24x) MB/s | 2,410 MB/s | 51.7 -> **8.4 us** (6.2x) | 18.5 -> **1.9 ms** (**9.7x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,126** (23x) | **15,075** (5.7x) | **1,138** (1.7x) MB/s | 1,156 MB/s | 59.1 -> **15.5 us** (3.8x) | 30.0 -> **4.5 ms** (**6.7x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,978** (21x) | **39,062** (13x) | **1,207** (2.0x) MB/s | 482 MB/s | 104.7 -> **56.6 us** (1.9x) | 383.3 -> **46.6 ms** (**8.2x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 29.1ms -> 46.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,978 MB/s**, SSE2 `find_byte` **39,062 MB/s**, statcache **104.7 -> 56.6 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **383.3 ms** to **46.6 ms** (**8.2x faster**, saving **673.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 513 ms | 139 ms | 502 ms | `ccache`: 138 ms · `sccache`: 156 ms | **162 ms** (3.1x) | **3.1 ms** (161x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 193 ms | 70 ms | 191 ms | `sccache`: 171 ms | **74 ms** (2.6x) | **4.8 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5561 ms | 5423 ms | 5561 ms | Gradle `--build-cache`: 5191 ms | — | **3.4 ms** (1655x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 360 ms | 131 ms | 355 ms | `ccache`: 128 ms · `sccache`: 147 ms | **274 ms** (1.29x) | **4.2 ms** (84x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 218 ms | 97 ms | 218 ms | `sccache`: 190 ms | **69 ms** (3.2x) | **5.0 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4636 ms | 4520 ms | 4636 ms | Gradle `--build-cache`: 4232 ms | — | **4.4 ms** (1056x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 565 ms | 162 ms | 568 ms | `ccache`: 164 ms · `sccache`: 185 ms | **153 ms** (3.7x) | **1.4 ms** (398x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 206 ms | 78 ms | 212 ms | `sccache`: 188 ms | **56 ms** (3.8x) | **2.3 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 6055 ms | 5441 ms | 6055 ms | Gradle `--build-cache`: 5455 ms | — | **1.7 ms** (3604x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 366 ms | 134 ms | 366 ms | `ccache`: 128 ms · `sccache`: 148 ms | **121 ms** (3.0x) | **1.2 ms** (313x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 222 ms | 100 ms | 237 ms | `sccache`: 212 ms | **50 ms** (4.8x) | **1.7 ms** (139x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4983 ms | 4961 ms | 4983 ms | Gradle `--build-cache`: 4616 ms | — | **1.2 ms** (4187x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 626 ms | 146 ms | 605 ms | `ccache`: 234 ms · `sccache`: 232 ms | **182 ms** (3.3x) | **2.2 ms** (269x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 390 ms | 154 ms | 375 ms | `sccache`: 317 ms | **126 ms** (3.0x) | **2.2 ms** (173x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4613 ms | 6393 ms | 4613 ms | Gradle `--build-cache`: 6957 ms | — | **6.2 ms** (739x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2213 ms | 280 ms | 2222 ms | `ccache`: 594 ms · `sccache`: 1305 ms | **335 ms** (6.6x) | **11.8 ms** (188x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 510 ms | 228 ms | 500 ms | `sccache`: 633 ms | **609 ms** (0.82x) | **9.3 ms** (54x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8128 ms | 7639 ms | 8128 ms | Gradle `--build-cache`: 7385 ms | — | **16.0 ms** (509x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **168**.
