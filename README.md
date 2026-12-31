# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b0639ce`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,223** (20x) | **18,324** (17x) | **1,227** (1.8x) MB/s | 411 MB/s | 97.9 -> **16.6 us** (5.9x) | 94.0 -> **7.0 ms** (**14x**) | 1x | 19.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,444** (25x) | **7,650** (8.0x) | **739** (1.25x) MB/s | 353 MB/s | 103.2 -> **16.4 us** (6.3x) | 121.1 -> **12.1 ms** (**10x**) | 1x | 55.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,899** (20x) | **46,231** (13x) | **1,535** (2.1x) MB/s | 2,366 MB/s | 41.8 -> **8.9 us** (4.7x) | 24.8 -> **2.2 ms** (**11x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,615** (47x) | **12,603** (4.3x) | **876** (1.24x) MB/s | 2,428 MB/s | 51.8 -> **8.2 us** (6.3x) | 15.3 -> **1.9 ms** (**7.9x**) | 1x | 13.0 MiB |
| **macOS ARM64 (Clang)** | ASM | **6,554** (27x) | **13,378** (5.8x) | **728** (1.47x) MB/s | 666 MB/s | 71.2 -> **16.5 us** (4.3x) | 58.5 -> **9.4 ms** (**6.2x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,940** (21x) | **25,554** (13x) | **1,223** (2.2x) MB/s | 455 MB/s | 168.5 -> **35.3 us** (4.8x) | 468.9 -> **45.0 ms** (**10x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): CRC32C HW/C ratio shifted 36.9x -> 24.6x
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 7.5ms -> 12.1ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 5.1ms -> 9.4ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 30.1ms -> 45.0ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,940 MB/s**, SSE2 `find_byte` **25,554 MB/s**, statcache **168.5 -> 35.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **468.9 ms** to **45.0 ms** (**10.4x faster**, saving **847.8 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 488 ms | 160 ms | 497 ms | `ccache`: 156 ms · `sccache`: 193 ms | **189 ms** (2.6x) | **3.2 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 203 ms | 74 ms | 193 ms | `sccache`: 200 ms | **85 ms** (2.3x) | **4.2 ms** (46x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5188 ms | 5320 ms | 5188 ms | Gradle `--build-cache`: 4831 ms | — | **3.7 ms** (1410x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 440 ms | 129 ms | 343 ms | `ccache`: 122 ms · `sccache`: 140 ms | **158 ms** (2.2x) | **4.3 ms** (80x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 209 ms | 94 ms | 212 ms | `sccache`: 191 ms | **68 ms** (3.1x) | **4.5 ms** (47x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4518 ms | 4488 ms | 4518 ms | Gradle `--build-cache`: 4227 ms | — | **5.2 ms** (872x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 447 ms | 149 ms | 448 ms | `ccache`: 150 ms · `sccache`: 164 ms | **141 ms** (3.2x) | **1.3 ms** (342x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 179 ms | 67 ms | 175 ms | `sccache`: 167 ms | **48 ms** (3.6x) | **2.1 ms** (82x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4377 ms | 4430 ms | 4377 ms | Gradle `--build-cache`: 3912 ms | — | **1.5 ms** (2861x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 358 ms | 134 ms | 357 ms | `ccache`: 130 ms · `sccache`: 147 ms | **121 ms** (2.9x) | **1.2 ms** (293x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 103 ms | 230 ms | `sccache`: 204 ms | **48 ms** (4.8x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4766 ms | 4683 ms | 4766 ms | Gradle `--build-cache`: 4435 ms | — | **1.2 ms** (4005x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 999 ms | 221 ms | 800 ms | `ccache`: 386 ms · `sccache`: 317 ms | **309 ms** (2.6x) | **2.1 ms** (379x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 544 ms | 229 ms | 549 ms | `sccache`: 587 ms | **270 ms** (2.0x) | **3.1 ms** (178x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5224 ms | 5101 ms | 5224 ms | Gradle `--build-cache`: 7207 ms | — | **3.3 ms** (1603x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2220 ms | 272 ms | 2289 ms | `ccache`: 401 ms · `sccache`: 1018 ms | **356 ms** (6.4x) | **8.8 ms** (260x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 509 ms | 235 ms | 510 ms | `sccache`: 648 ms | **218 ms** (2.3x) | **9.2 ms** (55x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8072 ms | 7711 ms | 8072 ms | Gradle `--build-cache`: 7257 ms | — | **20.5 ms** (394x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **202**.
