# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`b415710`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,441** (23x) | **17,282** (16x) | **1,053** (1.7x) MB/s | 376 MB/s | 86.5 -> **13.2 us** (6.5x) | 87.2 -> **8.3 ms** (**10x**) | 1x | 26.1 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,238** (24x) | **7,922** (8.0x) | **738** (1.24x) MB/s | 278 MB/s | 100.8 -> **16.9 us** (6.0x) | 150.4 -> **15.0 ms** (**10x**) | 1x | 66.5 MiB |
| **Linux x64 (GCC)** | ASM | **9,501** (21x) | **64,238** (18x) | **1,476** (2.0x) MB/s | 2,723 MB/s | 34.0 -> **4.7 us** (7.2x) | 11.2 -> **1.4 ms** (**7.8x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,082** (48x) | **12,715** (4.3x) | **879** (1.25x) MB/s | 2,261 MB/s | 52.7 -> **8.2 us** (6.4x) | 18.7 -> **2.2 ms** (**8.4x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,059** (21x) | **15,894** (16x) | **1,161** (1.6x) MB/s | 747 MB/s | 104.4 -> **15.7 us** (6.6x) | 42.9 -> **10.8 ms** (**4.0x**) | 10x | 2.6 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **8,991** (19x) | **49,958** (15x) | **1,301** (1.9x) MB/s | 551 MB/s | 74.0 -> **18.9 us** (3.9x) | 397.4 -> **40.1 ms** (**9.9x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux ARM64 (Fil-C): 12-job warm DAG shifted 11.0ms -> 15.0ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 6.3ms -> 10.8ms
- Windows x64 (MSVC+MASM64): 12-job warm DAG shifted 22.9ms -> 40.1ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **8,991 MB/s**, SSE2 `find_byte` **49,958 MB/s**, statcache **74.0 -> 18.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **397.4 ms** to **40.1 ms** (**9.9x faster**, saving **714.6 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 541 ms | 151 ms | 537 ms | `ccache`: 150 ms · `sccache`: 167 ms | **163 ms** (3.3x) | **4.1 ms** (132x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 200 ms | 71 ms | 201 ms | `sccache`: 176 ms | **72 ms** (2.8x) | **5.0 ms** (40x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5847 ms | 5531 ms | 5847 ms | Gradle `--build-cache`: 5622 ms | — | **3.9 ms** (1519x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 581 ms | 140 ms | 381 ms | `ccache`: 133 ms · `sccache`: 154 ms | **164 ms** (2.3x) | **5.0 ms** (76x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 261 ms | 112 ms | 245 ms | `sccache`: 220 ms | **81 ms** (3.0x) | **5.9 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 5406 ms | 5346 ms | 5406 ms | Gradle `--build-cache`: 5000 ms | — | **4.9 ms** (1094x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 359 ms | 104 ms | 349 ms | `ccache`: 105 ms · `sccache`: 122 ms | **85 ms** (4.1x) | **0.9 ms** (406x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 148 ms | 54 ms | 148 ms | `sccache`: 133 ms | **37 ms** (4.0x) | **1.6 ms** (92x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 3925 ms | 4047 ms | 3925 ms | Gradle `--build-cache`: 3386 ms | — | **0.9 ms** (4512x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 387 ms | 140 ms | 374 ms | `ccache`: 136 ms · `sccache`: 158 ms | **115 ms** (3.3x) | **1.3 ms** (281x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 240 ms | 105 ms | 241 ms | `sccache`: 217 ms | **50 ms** (4.8x) | **1.8 ms** (132x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 5134 ms | 5006 ms | 5134 ms | Gradle `--build-cache`: 4728 ms | — | **1.3 ms** (3980x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 842 ms | 195 ms | 834 ms | `ccache`: 336 ms · `sccache`: 307 ms | **229 ms** (3.6x) | **2.9 ms** (289x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 526 ms | 234 ms | 504 ms | `sccache`: 513 ms | **204 ms** (2.5x) | **4.0 ms** (125x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5493 ms | 6075 ms | 5493 ms | Gradle `--build-cache`: 4600 ms | — | **3.8 ms** (1445x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1609 ms | 205 ms | 1625 ms | `ccache`: 277 ms · `sccache`: 730 ms | **228 ms** (7.1x) | **3.5 ms** (459x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 406 ms | 180 ms | 402 ms | `sccache`: 530 ms | **164 ms** (2.5x) | **3.4 ms** (118x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6578 ms | 6431 ms | 6578 ms | Gradle `--build-cache`: 6084 ms | — | **4.5 ms** (1462x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **220**.
