# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`e3449bc`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **9,426** (26x) | **23,560** (19x) | **1,314** (1.9x) MB/s | 435 MB/s | 100.4 -> **8.7 us** (11x) | 68.2 -> **7.0 ms** (**9.7x**) | 1x | 23.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,311** (24x) | **7,910** (8.2x) | **738** (1.20x) MB/s | 322 MB/s | 170.9 -> **10.6 us** (16x) | 145.1 -> **12.4 ms** (**12x**) | 1x | 60.5 MiB |
| **Linux x64 (GCC)** | ASM | **11,035** (21x) | **66,964** (16x) | **1,524** (3.2x) MB/s | 2,848 MB/s | 38.2 -> **5.1 us** (7.5x) | 13.4 -> **1.9 ms** (**7.0x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,269** (49x) | **12,540** (4.3x) | **877** (1.24x) MB/s | 2,377 MB/s | 48.5 -> **4.0 us** (12x) | 14.0 -> **1.9 ms** (**7.5x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,742** (17x) | **13,809** (6.1x) | **1,215** (1.7x) MB/s | 1,326 MB/s | 59.7 -> **9.9 us** (6.1x) | 30.3 -> **4.9 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,968** (21x) | **28,895** (27x) | **1,227** (2.1x) MB/s | 441 MB/s | 113.5 -> **33.8 us** (3.4x) | 405.5 -> **39.8 ms** (**10x**) | 2x | 5.4 MiB |

### Noise / Drift Notices (non-failing)
- macOS ARM64 (Clang): CRC32C HW/C ratio shifted 24.6x -> 17.3x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,968 MB/s**, SSE2 `find_byte` **28,895 MB/s**, statcache **113.5 -> 33.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **405.5 ms** to **39.8 ms** (**10.2x faster**, saving **731.4 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 628 ms | 120 ms | 373 ms | `ccache`: 115 ms · `sccache`: 127 ms | **132 ms** (2.8x) | **2.6 ms** (145x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 164 ms | 59 ms | 162 ms | `sccache`: 144 ms | **107 ms** (1.5x) | **3.6 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4437 ms | 4256 ms | 4437 ms | Gradle `--build-cache`: 3964 ms | — | **2.3 ms** (1963x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 386 ms | 150 ms | 401 ms | `ccache`: 137 ms · `sccache`: 161 ms | **178 ms** (2.3x) | **4.5 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 237 ms | 110 ms | 236 ms | `sccache`: 217 ms | **172 ms** (1.38x) | **5.2 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5139 ms | 4966 ms | 5139 ms | Gradle `--build-cache`: 4668 ms | — | **4.5 ms** (1147x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 361 ms | 120 ms | 341 ms | `ccache`: 123 ms · `sccache`: 132 ms | **114 ms** (3.0x) | **1.0 ms** (341x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 154 ms | 61 ms | 154 ms | `sccache`: 144 ms | **85 ms** (1.8x) | **1.8 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3625 ms | 3447 ms | 3625 ms | Gradle `--build-cache`: 3223 ms | — | **1.3 ms** (2767x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 348 ms | 130 ms | 345 ms | `ccache`: 123 ms · `sccache`: 146 ms | **123 ms** (2.8x) | **1.0 ms** (335x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 211 ms | 96 ms | 214 ms | `sccache`: 194 ms | **125 ms** (1.7x) | **1.8 ms** (122x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5248 ms | 5165 ms | 5248 ms | Gradle `--build-cache`: 4724 ms | — | **1.3 ms** (4133x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 668 ms | 166 ms | 673 ms | `ccache`: 284 ms · `sccache`: 269 ms | **281 ms** (2.4x) | **2.0 ms** (338x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 486 ms | 174 ms | 416 ms | `sccache`: 397 ms | **293 ms** (1.42x) | **2.8 ms** (149x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4352 ms | 4378 ms | 4352 ms | Gradle `--build-cache`: 4407 ms | — | **2.5 ms** (1769x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2278 ms | 290 ms | 2255 ms | `ccache`: 383 ms · `sccache`: 1531 ms | **324 ms** (7.0x) | **9.3 ms** (242x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 539 ms | 242 ms | 554 ms | `sccache`: 777 ms | **408 ms** (1.36x) | **12.7 ms** (44x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8348 ms | 8002 ms | 8348 ms | Gradle `--build-cache`: 7447 ms | — | **16.4 ms** (511x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **125**.
