# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`7e17f63`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,865** (21x) | **16,195** (16x) | **1,039** (1.8x) MB/s | 330 MB/s | 178.8 -> **24.0 us** (7.5x) | 101.3 -> **11.2 ms** (**9.0x**) | 1x | 27.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,325** (24x) | **8,015** (8.2x) | **736** (1.23x) MB/s | 281 MB/s | 183.7 -> **16.7 us** (11x) | 152.6 -> **12.6 ms** (**12x**) | 1x | 50.0 MiB |
| **Linux x64 (GCC)** | ASM | **8,763** (20x) | **55,242** (16x) | **1,247** (3.2x) MB/s | 2,283 MB/s | 50.7 -> **9.6 us** (5.3x) | 16.5 -> **2.5 ms** (**6.6x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,718** (47x) | **12,585** (4.3x) | **875** (1.25x) MB/s | 2,406 MB/s | 49.4 -> **6.1 us** (8.1x) | 14.6 -> **1.9 ms** (**7.8x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **5,778** (19x) | **6,286** (3.2x) | **733** (1.29x) MB/s | 659 MB/s | 82.9 -> **23.6 us** (3.5x) | 53.9 -> **5.7 ms** (**9.4x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,063** (21x) | **45,334** (26x) | **1,446** (2.2x) MB/s | 600 MB/s | 88.2 -> **34.0 us** (2.6x) | 405.1 -> **31.0 ms** (**13x**) | 2x | 5.5 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.1x -> 20.6x
- Linux x64 (Fil-C): 12-job warm DAG shifted 6.4ms -> 11.2ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,063 MB/s**, SSE2 `find_byte` **45,334 MB/s**, statcache **88.2 -> 34.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **405.1 ms** to **31.0 ms** (**13.1x faster**, saving **748.2 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 748 ms | 166 ms | 559 ms | `ccache`: 166 ms · `sccache`: 188 ms | **386 ms** (1.45x) | **3.5 ms** (158x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 210 ms | 76 ms | 205 ms | `sccache`: 194 ms | **140 ms** (1.46x) | **4.7 ms** (44x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5775 ms | 5532 ms | 5775 ms | Gradle `--build-cache`: 5222 ms | — | **3.6 ms** (1609x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 429 ms | 140 ms | 392 ms | `ccache`: 142 ms · `sccache`: 163 ms | **301 ms** (1.30x) | **4.8 ms** (82x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 250 ms | 110 ms | 248 ms | `sccache`: 221 ms | **175 ms** (1.42x) | **5.1 ms** (49x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5245 ms | 5299 ms | 5245 ms | Gradle `--build-cache`: 4943 ms | — | **4.4 ms** (1195x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 447 ms | 150 ms | 451 ms | `ccache`: 156 ms · `sccache`: 176 ms | **166 ms** (2.7x) | **1.4 ms** (317x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 207 ms | 173 ms | 207 ms | `sccache`: 202 ms | **114 ms** (1.8x) | **2.3 ms** (90x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4775 ms | 4386 ms | 4775 ms | Gradle `--build-cache`: 4354 ms | — | **1.8 ms** (2697x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 361 ms | 137 ms | 363 ms | `ccache`: 128 ms · `sccache`: 149 ms | **135 ms** (2.7x) | **1.1 ms** (333x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 229 ms | 104 ms | 229 ms | `sccache`: 200 ms | **133 ms** (1.7x) | **1.8 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4804 ms | 4730 ms | 4804 ms | Gradle `--build-cache`: 4455 ms | — | **1.3 ms** (3782x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1016 ms | 221 ms | 899 ms | `ccache`: 499 ms · `sccache`: 388 ms | **361 ms** (2.5x) | **2.6 ms** (346x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 562 ms | 218 ms | 594 ms | `sccache`: 603 ms | **424 ms** (1.40x) | **3.3 ms** (182x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 9354 ms | 7991 ms | 9354 ms | Gradle `--build-cache`: 6911 ms | — | **3.5 ms** (2642x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1724 ms | 238 ms | 1713 ms | `ccache`: 495 ms · `sccache`: 1148 ms | **358 ms** (4.8x) | **7.8 ms** (218x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 452 ms | 199 ms | 447 ms | `sccache`: 905 ms | **326 ms** (1.37x) | **7.1 ms** (63x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6404 ms | 5987 ms | 6404 ms | Gradle `--build-cache`: 5846 ms | — | **12.1 ms** (528x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **122**.
