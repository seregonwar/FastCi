# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`cd84905`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **8,863** (20x) | **20,011** (17x) | **1,311** (1.8x) MB/s | 437 MB/s | 91.1 -> **15.9 us** (5.7x) | 92.8 -> **7.9 ms** (**12x**) | 1x | 19.8 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **13,766** (37x) | **12,069** (8.2x) | **937** (1.18x) MB/s | 440 MB/s | 78.2 -> **12.3 us** (6.4x) | 101.3 -> **7.5 ms** (**13x**) | 1x | 55.7 MiB |
| **Linux x64 (GCC)** | ASM | **8,988** (21x) | **46,614** (13x) | **1,540** (2.1x) MB/s | 2,366 MB/s | 40.8 -> **8.9 us** (4.6x) | 15.4 -> **2.2 ms** (**7.1x**) | 1x | 13.9 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,510** (47x) | **12,559** (4.0x) | **875** (1.24x) MB/s | 2,300 MB/s | 52.7 -> **8.2 us** (6.4x) | 17.6 -> **2.1 ms** (**8.5x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **7,467** (27x) | **15,584** (5.6x) | **892** (1.34x) MB/s | 570 MB/s | 65.1 -> **15.2 us** (4.3x) | 35.6 -> **5.1 ms** (**7.0x**) | 10x | 2.5 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **7,371** (18x) | **41,408** (15x) | **1,084** (2.0x) MB/s | 471 MB/s | 86.5 -> **22.9 us** (3.8x) | 476.9 -> **30.1 ms** (**16x**) | 2x | 5.1 MiB |

### Noise / Drift Notices (non-failing)
- Linux x64 (Fil-C): CRC32C HW/C ratio shifted 26.0x -> 20.3x
- Linux x64 (Fil-C): 12-job warm DAG shifted 4.7ms -> 7.9ms

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **7,371 MB/s**, SSE2 `find_byte` **41,408 MB/s**, statcache **86.5 -> 22.9 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **476.9 ms** to **30.1 ms** (**15.8x faster**, saving **893.5 billed ms** per run).

### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)

| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |
|---|---|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | CMake + Ninja (32 TUs) | 791 ms | 152 ms | 463 ms | `ccache`: 153 ms · `sccache`: 172 ms | **184 ms** (2.5x) | **3.0 ms** (157x) |
| **Linux x64 (Fil-C)** | Cargo (3 crates) | 192 ms | 72 ms | 192 ms | `sccache`: 185 ms | **77 ms** (2.5x) | **3.8 ms** (51x) |
| **Linux x64 (Fil-C)** | Java / Gradle (24 classes) | 4917 ms | 4875 ms | 4917 ms | Gradle `--build-cache`: 4278 ms | — | **3.4 ms** (1438x) |
| **Linux ARM64 (Fil-C)** | CMake + Ninja (32 TUs) | 262 ms | 88 ms | 244 ms | `ccache`: 80 ms · `sccache`: 91 ms | **103 ms** (2.4x) | **2.7 ms** (90x) |
| **Linux ARM64 (Fil-C)** | Cargo (3 crates) | 155 ms | 72 ms | 158 ms | `sccache`: 140 ms | **52 ms** (3.0x) | **3.2 ms** (50x) |
| **Linux ARM64 (Fil-C)** | Java / Gradle (24 classes) | 2736 ms | 2605 ms | 2736 ms | Gradle `--build-cache`: 2487 ms | — | **5.1 ms** (541x) |
| **Linux x64 (GCC)** | CMake + Ninja (32 TUs) | 429 ms | 139 ms | 424 ms | `ccache`: 155 ms · `sccache`: 155 ms | **132 ms** (3.2x) | **1.2 ms** (347x) |
| **Linux x64 (GCC)** | Cargo (3 crates) | 171 ms | 171 ms | 172 ms | `sccache`: 160 ms | **47 ms** (3.7x) | **1.9 ms** (89x) |
| **Linux x64 (GCC)** | Java / Gradle (24 classes) | 4052 ms | 4132 ms | 4052 ms | Gradle `--build-cache`: 3943 ms | — | **1.4 ms** (2834x) |
| **Linux ARM64 (GCC)** | CMake + Ninja (32 TUs) | 372 ms | 139 ms | 374 ms | `ccache`: 134 ms · `sccache`: 153 ms | **129 ms** (2.9x) | **1.2 ms** (309x) |
| **Linux ARM64 (GCC)** | Cargo (3 crates) | 232 ms | 119 ms | 232 ms | `sccache`: 217 ms | **50 ms** (4.6x) | **1.7 ms** (133x) |
| **Linux ARM64 (GCC)** | Java / Gradle (24 classes) | 4992 ms | 4907 ms | 4992 ms | Gradle `--build-cache`: 4639 ms | — | **1.1 ms** (4341x) |
| **macOS ARM64 (Clang)** | CMake + Ninja (32 TUs) | 1463 ms | 385 ms | 1171 ms | `ccache`: 282 ms · `sccache`: 326 ms | **331 ms** (3.5x) | **2.6 ms** (442x) |
| **macOS ARM64 (Clang)** | Cargo (3 crates) | 417 ms | 157 ms | 366 ms | `sccache`: 354 ms | **139 ms** (2.6x) | **2.6 ms** (139x) |
| **macOS ARM64 (Clang)** | Java / Gradle (24 classes) | 5157 ms | 5741 ms | 5157 ms | Gradle `--build-cache`: 7217 ms | — | **5.2 ms** (992x) |
| **Windows x64 (MSVC+MASM64)** | CMake + Ninja (32 TUs) | 2071 ms | 280 ms | 2037 ms | `ccache`: 412 ms · `sccache`: 915 ms | **324 ms** (6.3x) | **6.6 ms** (308x) |
| **Windows x64 (MSVC+MASM64)** | Cargo (3 crates) | 529 ms | 242 ms | 550 ms | `sccache`: 663 ms | **224 ms** (2.5x) | **6.6 ms** (83x) |
| **Windows x64 (MSVC+MASM64)** | Java / Gradle (24 classes) | 7941 ms | 7717 ms | 7941 ms | Gradle `--build-cache`: 7140 ms | — | **11.3 ms** (703x) |

_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; ccache and sccache are compiler-only (ccache explicitly does not support linking). Windows uses MSVC link.exe, which FastCi currently passes through._

Total archived runs in [`history.json`](history.json): **201**.
