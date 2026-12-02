# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`fa1374d`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,999** (21x) | **20,029** (17x) | **1,324** (1.8x) MB/s | 447 MB/s | 125.2 -> **18.3 us** (6.9x) | 178.8 -> **7.4 ms** (**24x**) | 1x | 22.0 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,458** (25x) | **8,011** (8.0x) | **740** (1.20x) MB/s | 306 MB/s | 179.1 -> **15.4 us** (12x) | 154.3 -> **12.4 ms** (**12x**) | 1x | 56.4 MiB |
| **Linux x64 (GCC)** | ASM | **8,854** (20x) | **46,431** (13x) | **1,530** (2.1x) MB/s | 2,307 MB/s | 42.2 -> **10.4 us** (4.1x) | 19.2 -> **2.3 ms** (**8.3x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,245** (47x) | **12,470** (4.0x) | **874** (1.23x) MB/s | 2,263 MB/s | 51.9 -> **6.3 us** (8.2x) | 34.3 -> **2.0 ms** (**17x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,479** (28x) | **13,699** (5.5x) | **1,202** (2.0x) MB/s | 615 MB/s | 294.1 -> **20.5 us** (14x) | 54.9 -> **6.0 ms** (**9.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,122** (21x) | **38,936** (15x) | **1,211** (2.0x) MB/s | 471 MB/s | 126.6 -> **54.1 us** (2.3x) | 411.5 -> **41.2 ms** (**10.0x**) | 2x | 5.3 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.8x

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,122 MB/s**, SSE2 `find_byte` **38,936 MB/s**, statcache **126.6 -> 54.1 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **411.5 ms** to **41.2 ms** (**10.0x faster**, saving **740.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 443 ms | 176 ms | 1214 ms | `ccache`: 148 ms | **317 ms** (3.8x) | **2.9 ms** (424x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 181 ms | 69 ms | 184 ms | `sccache`: n/a | **127 ms** (1.45x) | **4.0 ms** (47x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4346 ms | 4403 ms | 4346 ms | Gradle `--build-cache`: 4080 ms | — | **3.0 ms** (1444x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 528 ms | 140 ms | 377 ms | `ccache`: 136 ms | **304 ms** (1.24x) | **4.3 ms** (87x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 238 ms | 112 ms | 247 ms | `sccache`: n/a | **141 ms** (1.7x) | **5.2 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5106 ms | 5326 ms | 5106 ms | Gradle `--build-cache`: 4608 ms | — | **4.3 ms** (1177x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 476 ms | 152 ms | 468 ms | `ccache`: 150 ms | **173 ms** (2.7x) | **1.3 ms** (372x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 191 ms | 71 ms | 186 ms | `sccache`: 177 ms | **90 ms** (2.1x) | **2.2 ms** (84x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4835 ms | 4542 ms | 4835 ms | Gradle `--build-cache`: 4091 ms | — | **1.5 ms** (3311x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 426 ms | 149 ms | 403 ms | `ccache`: 145 ms | **151 ms** (2.7x) | **1.2 ms** (347x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 246 ms | 110 ms | 244 ms | `sccache`: 226 ms | **121 ms** (2.0x) | **2.0 ms** (125x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5460 ms | 5240 ms | 5460 ms | Gradle `--build-cache`: 4976 ms | — | **1.3 ms** (4233x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 656 ms | 164 ms | 1002 ms | `ccache`: 385 ms | **263 ms** (3.8x) | **1.9 ms** (522x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 546 ms | 225 ms | 440 ms | `sccache`: 611 ms | **281 ms** (1.6x) | **2.8 ms** (160x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 4206 ms | 3638 ms | 4206 ms | Gradle `--build-cache`: 5094 ms | — | **3.1 ms** (1344x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2296 ms | 307 ms | 2287 ms | `ccache`: 400 ms | **2336 ms** (0.98x) | **10.6 ms** (215x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 520 ms | 240 ms | 504 ms | `sccache`: n/a | **307 ms** (1.6x) | **8.9 ms** (57x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8146 ms | 7804 ms | 8146 ms | Gradle `--build-cache`: 7408 ms | — | **16.2 ms** (503x) |

Total archived runs in [`history.json`](history.json): **90**.
