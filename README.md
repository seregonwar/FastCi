# FastCi Benchmark Data (`bench-data`)

Automatically published from `main` by `.github/workflows/bench.yml`. No bot commits touch `main`.

![FastCi Benchmarks](svg/hero-light.svg)

![FastCi Trends](svg/trend-light.svg)

## FastCi Continuous Benchmarks (`20f95d8`)

| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | BLAKE3-7R ASM | `slibz` unpack | Statcache Cold -> Hot | 12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Linux x64 (Fil-C)** | Fil-C SaRCAsm | **7,086** (25x) | **17,902** (19x) | 531 MB/s | 345 MB/s | 251.3 -> **1.2 us** (201x) | 108.8 -> **8.1 ms** (**13x**) | 1x | 23.2 MiB |
| **Linux ARM64 (Fil-C)** | Fil-C SaRCAsm | **9,351** (24x) | **7,886** (7.9x) | 364 MB/s | 278 MB/s | 278.9 -> **1.3 us** (209x) | 182.5 -> **12.2 ms** (**15x**) | 1x | 43.9 MiB |
| **Linux x64 (GCC)** | ASM | **7,553** (21x) | **43,356** (15x) | 566 MB/s | 2,075 MB/s | 69.2 -> **0.5 us** (130x) | 25.3 -> **1.8 ms** (**14x**) | 1x | 13.8 MiB |
| **Linux ARM64 (GCC)** | ASM | **21,930** (48x) | **12,491** (4.0x) | 364 MB/s | 2,315 MB/s | 101.8 -> **0.7 us** (156x) | 20.9 -> **2.0 ms** (**10x**) | 1x | 12.9 MiB |
| **macOS ARM64 (Clang)** | ASM | **4,918** (28x) | **15,957** (8.5x) | 191 MB/s | 530 MB/s | 124.4 -> **1.2 us** (101x) | 66.7 -> **8.0 ms** (**8.3x**) | 10x | 2.3 MiB |
| **Windows x64 (MSVC+MASM64)** | ASM | **10,881** (20x) | **61,444** (15x) | 451 MB/s | 764 MB/s | 106.4 -> **2.8 us** (38x) | 484.4 -> **22.0 ms** (**22x**) | 2x | 4.9 MiB |

> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C **10,881 MB/s**, SSE2 `find_byte` **61,444 MB/s**, statcache **106.4 -> 2.8 us/file**, and CAS hardlink/move restore cut the 12-job DAG from **484.4 ms** to **22.0 ms** (**22.0x faster**, saving **924.7 billed ms** per run).

Total archived runs in [`history.json`](history.json): **1**.
