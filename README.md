# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`a6d03a6`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **10,374** (21x) | **27,648** (14x) | **1,331** (3.0x) MB/s | 647 MB/s | 104.1 -> **16.4 us** (6.4x) | 99.9 -> **7.8 ms** (**13x**) | 1x | 25.6 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,526** (25x) | **8,060** (8.2x) | **738** (1.22x) MB/s | 312 MB/s | 161.9 -> **14.3 us** (11x) | 126.8 -> **12.2 ms** (**10x**) | 1x | 58.3 MiB |
| **Linux x64 (GCC)** | ASM | **7,939** (21x) | **42,604** (15x) | **1,250** (2.1x) MB/s | 1,879 MB/s | 47.8 -> **11.1 us** (4.3x) | 20.2 -> **2.9 ms** (**6.9x**) | 1x | 14.1 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,700** (50x) | **12,660** (4.0x) | **879** (1.25x) MB/s | 2,421 MB/s | 49.0 -> **6.2 us** (7.9x) | 15.4 -> **1.9 ms** (**7.9x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,463** (21x) | **15,248** (5.4x) | **1,220** (1.8x) MB/s | 1,489 MB/s | 77.8 -> **15.5 us** (5.0x) | 26.9 -> **5.0 ms** (**5.4x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,087** (21x) | **38,095** (29x) | **1,216** (2.0x) MB/s | 470 MB/s | 132.4 -> **53.3 us** (2.5x) | 454.1 -> **46.5 ms** (**9.8x**) | 2x | 5.2 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,087 MB/s**, SSE2 `find_byte` **38,095 MB/s**, statcache **132.4 -> 53.3 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **454.1 ms** to **46.5 ms** (**9.8x faster**, saving **815.1 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 439 ms | 133 ms | 434 ms | `ccache`: 137 ms · `sccache`: 153 ms | **269 ms** (1.6x) | **2.7 ms** (163x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 189 ms | 80 ms | 174 ms | `sccache`: 168 ms | **120 ms** (1.46x) | **3.6 ms** (48x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4241 ms | 4099 ms | 4241 ms | Gradle `--build-cache`: 3498 ms | — | **2.8 ms** (1537x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 344 ms | 125 ms | 334 ms | `ccache`: 116 ms · `sccache`: 136 ms | **263 ms** (1.27x) | **3.9 ms** (86x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 208 ms | 93 ms | 207 ms | `sccache`: 178 ms | **145 ms** (1.43x) | **4.7 ms** (44x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4434 ms | 4386 ms | 4434 ms | Gradle `--build-cache`: 4089 ms | — | **4.3 ms** (1031x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 551 ms | 157 ms | 549 ms | `ccache`: 164 ms · `sccache`: 181 ms | **184 ms** (3.0x) | **1.4 ms** (379x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 209 ms | 78 ms | 205 ms | `sccache`: 187 ms | **114 ms** (1.8x) | **2.5 ms** (81x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5332 ms | 5214 ms | 5332 ms | Gradle `--build-cache`: 4861 ms | — | **1.7 ms** (3082x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 355 ms | 133 ms | 351 ms | `ccache`: 129 ms · `sccache`: 145 ms | **135 ms** (2.6x) | **1.1 ms** (325x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 221 ms | 99 ms | 216 ms | `sccache`: 189 ms | **128 ms** (1.7x) | **1.8 ms** (119x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4715 ms | 4619 ms | 4715 ms | Gradle `--build-cache`: 4262 ms | — | **1.2 ms** (4065x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 541 ms | 132 ms | 562 ms | `ccache`: 217 ms · `sccache`: 196 ms | **236 ms** (2.4x) | **1.9 ms** (288x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 341 ms | 133 ms | 344 ms | `sccache`: 330 ms | **238 ms** (1.44x) | **2.4 ms** (145x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 3037 ms | 2934 ms | 3037 ms | Gradle `--build-cache`: 2995 ms | — | **3.2 ms** (935x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2265 ms | 274 ms | 2278 ms | `ccache`: 427 ms · `sccache`: 1546 ms | **509 ms** (4.5x) | **12.1 ms** (189x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 557 ms | 232 ms | 531 ms | `sccache`: 805 ms | **465 ms** (1.14x) | **10.3 ms** (52x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8542 ms | 8115 ms | 8542 ms | Gradle `--build-cache`: 7569 ms | — | **17.6 ms** (486x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **116**.
