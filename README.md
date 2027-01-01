# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`3778077`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,935** (21x) | **16,181** (16x) | **1,048** (1.8x) MB/s | 340 MB/s | 106.3 -> **18.1 us** (5.9x) | 97.4 -> **10.1 ms** (**9.6x**) | 1x | 22.5 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,390** (24x) | **7,889** (7.9x) | **740** (1.22x) MB/s | 304 MB/s | 105.9 -> **17.9 us** (5.9x) | 140.4 -> **13.6 ms** (**10x**) | 1x | 51.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,939** (21x) | **40,825** (13x) | **1,269** (2.1x) MB/s | 1,853 MB/s | 47.3 -> **9.5 us** (5.0x) | 19.7 -> **2.9 ms** (**6.7x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **22,038** (48x) | **12,585** (4.2x) | **878** (1.25x) MB/s | 2,315 MB/s | 52.5 -> **8.3 us** (6.3x) | 15.3 -> **1.9 ms** (**8.2x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,190** (23x) | **14,634** (6.4x) | **900** (1.43x) MB/s | 988 MB/s | 65.6 -> **18.3 us** (3.6x) | 43.1 -> **6.6 ms** (**6.5x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **9,012** (21x) | **44,069** (13x) | **1,465** (2.0x) MB/s | 596 MB/s | 73.7 -> **22.8 us** (3.2x) | 856.7 -> **28.8 ms** (**30x**) | 2x | 5.0 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): 12-job warm DAG shifted 5.4ms -> 10.1ms
- macOS ARM64 (Clang): 12-job warm DAG shifted 4.5ms -> 6.6ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **9,012 MB/s**, SSE2 `find_byte` **44,069 MB/s**, statcache **73.7 -> 22.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **856.7 ms** to **28.8 ms** (**29.7x faster**, saving **1655.9 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 793 ms | 166 ms | 560 ms | `ccache`: 163 ms · `sccache`: 193 ms | **198 ms** (2.8x) | **4.2 ms** (133x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 208 ms | 76 ms | 203 ms | `sccache`: 189 ms | **78 ms** (2.6x) | **5.7 ms** (35x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 5947 ms | 5420 ms | 5947 ms | Gradle `--build-cache`: 5103 ms | — | **4.2 ms** (1403x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 408 ms | 133 ms | 362 ms | `ccache`: 127 ms · `sccache`: 150 ms | **167 ms** (2.2x) | **4.7 ms** (77x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 224 ms | 106 ms | 224 ms | `sccache`: 207 ms | **76 ms** (3.0x) | **5.4 ms** (42x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 4936 ms | 4828 ms | 4936 ms | Gradle `--build-cache`: 4591 ms | — | **3.9 ms** (1266x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 544 ms | 158 ms | 546 ms | `ccache`: 158 ms · `sccache`: 186 ms | **149 ms** (3.7x) | **1.4 ms** (377x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 197 ms | 74 ms | 194 ms | `sccache`: 185 ms | **56 ms** (3.5x) | **2.3 ms** (85x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 5794 ms | 5660 ms | 5794 ms | Gradle `--build-cache`: 5107 ms | — | **1.7 ms** (3429x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 362 ms | 133 ms | 367 ms | `ccache`: 129 ms · `sccache`: 152 ms | **121 ms** (3.0x) | **1.2 ms** (303x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 215 ms | 99 ms | 220 ms | `sccache`: 200 ms | **46 ms** (4.8x) | **1.7 ms** (127x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4751 ms | 4717 ms | 4751 ms | Gradle `--build-cache`: 4328 ms | — | **1.1 ms** (4204x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 835 ms | 217 ms | 857 ms | `ccache`: 362 ms · `sccache`: 299 ms | **266 ms** (3.2x) | **2.3 ms** (376x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 465 ms | 187 ms | 476 ms | `sccache`: 435 ms | **174 ms** (2.7x) | **3.2 ms** (150x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 6450 ms | 6087 ms | 6450 ms | Gradle `--build-cache`: 4848 ms | — | **5.6 ms** (1152x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 1695 ms | 358 ms | 1988 ms | `ccache`: 330 ms · `sccache`: 800 ms | **337 ms** (5.9x) | **6.1 ms** (324x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 458 ms | 197 ms | 434 ms | `sccache`: 555 ms | **184 ms** (2.4x) | **6.7 ms** (65x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 6351 ms | 6220 ms | 6351 ms | Gradle `--build-cache`: 5767 ms | — | **10.5 ms** (604x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **209**.
