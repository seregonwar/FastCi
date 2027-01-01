# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`2884a87`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,974** (21x) | **16,120** (16x) | **1,046** (1.8x) MB/s | 336 MB/s | 108.3 -> **18.5 us** (5.9x) | 99.8 -> **9.8 ms** (**10x**) | 1x | 26.3 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,540** (25x) | **7,709** (7.8x) | **735** (1.27x) MB/s | 300 MB/s | 97.8 -> **15.2 us** (6.4x) | 137.2 -> **14.7 ms** (**9.3x**) | 1x | 59.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,572** (21x) | **43,376** (15x) | **1,178** (2.0x) MB/s | 2,125 MB/s | 42.5 -> **6.3 us** (6.7x) | 18.2 -> **1.9 ms** (**9.4x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **20,846** (46x) | **12,523** (4.0x) | **879** (1.25x) MB/s | 2,308 MB/s | 52.0 -> **8.4 us** (6.2x) | 19.0 -> **2.1 ms** (**9.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,190** (25x) | **15,831** (7.8x) | **907** (1.6x) MB/s | 267 MB/s | 62.3 -> **12.0 us** (5.2x) | 43.9 -> **7.5 ms** (**5.8x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,915** (21x) | **40,418** (14x) | **1,216** (2.1x) MB/s | 484 MB/s | 106.7 -> **35.0 us** (3.0x) | 400.2 -> **46.0 ms** (**8.7x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.5ms -> 9.8ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,915 MB/s**, SSE2 `find_byte` **40,418 MB/s**, statcache **106.7 -> 35.0 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **400.2 ms** to **46.0 ms** (**8.7x faster**, saving **708.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 605 ms | 160 ms | 548 ms | `ccache`: 163 ms · `sccache`: 180 ms | **181 ms** (3.0x) | **4.8 ms** (115x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 200 ms | 75 ms | 204 ms | `sccache`: 187 ms | **78 ms** (2.6x) | **5.7 ms** (36x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5449 ms | 5502 ms | 5449 ms | Gradle `--build-cache`: 5079 ms | — | **4.6 ms** (1190x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 383 ms | 139 ms | 377 ms | `ccache`: 132 ms · `sccache`: 154 ms | **156 ms** (2.4x) | **4.9 ms** (77x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 236 ms | 106 ms | 238 ms | `sccache`: 214 ms | **74 ms** (3.2x) | **5.2 ms** (45x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4945 ms | 4847 ms | 4945 ms | Gradle `--build-cache`: 4586 ms | — | **4.3 ms** (1142x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 477 ms | 141 ms | 481 ms | `ccache`: 133 ms · `sccache`: 148 ms | **107 ms** (4.5x) | **1.2 ms** (411x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 193 ms | 69 ms | 188 ms | `sccache`: 165 ms | **50 ms** (3.8x) | **2.2 ms** (87x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5296 ms | 5053 ms | 5296 ms | Gradle `--build-cache`: 4670 ms | — | **1.4 ms** (3756x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 376 ms | 139 ms | 370 ms | `ccache`: 135 ms · `sccache`: 153 ms | **109 ms** (3.4x) | **1.3 ms** (287x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 234 ms | 104 ms | 233 ms | `sccache`: 204 ms | **49 ms** (4.8x) | **1.8 ms** (131x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5069 ms | 4869 ms | 5069 ms | Gradle `--build-cache`: 4655 ms | — | **1.3 ms** (3929x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1005 ms | 185 ms | 750 ms | `ccache`: 291 ms · `sccache`: 332 ms | **200 ms** (3.8x) | **2.3 ms** (325x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 473 ms | 181 ms | 494 ms | `sccache`: 534 ms | **203 ms** (2.4x) | **3.5 ms** (141x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5312 ms | 5535 ms | 5312 ms | Gradle `--build-cache`: 4359 ms | — | **3.3 ms** (1605x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2134 ms | 249 ms | 2151 ms | `ccache`: 359 ms · `sccache`: 971 ms | **310 ms** (6.9x) | **5.4 ms** (399x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 489 ms | 240 ms | 484 ms | `sccache`: 641 ms | **202 ms** (2.4x) | **5.3 ms** (92x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 8416 ms | 8161 ms | 8416 ms | Gradle `--build-cache`: 7436 ms | — | **7.8 ms** (1072x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **226**.
