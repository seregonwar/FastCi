# FastCi

**FastCi** is a hardened, ultra-low-overhead CI/CD pipeline engine and build-acceleration infrastructure written in strict **C11 + Assembly**, engineered for **Fil-C** memory-safe compilation (**InvisiCaps + FUGC + SaRCAsm**) as well as native toolchains across Linux (`x86_64`, `aarch64`), macOS (`arm64`), and Windows (`x86_64`).

## Highlights

- **Strict C11 + SaRCAsm Assembly**: Compiled with `-Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion` and hand-tuned, memory-safe assembly kernels (`src/asm/x86_64.s`, `src/asm/aarch64.s`, `src/asm/aarch64_darwin.s`) that assemble cleanly under **Fil-C SaRCAsm** (without `-yolo-assembler`) as well as standard GAS/Clang assemblers:
  - 7-round **BLAKE3** SIMD compression (`SSE2` / `NEON`)
  - Hardware-accelerated **CRC32C** (`crc32q`/`crc32b` on `x86_64`, `crc32cx`/`crc32cb` on `aarch64`)
  - SIMD/SWAR **`find_byte`** (`pcmpeqb`/`pmovmskb` on `x86_64`, SWAR on `aarch64`) for fast C/C++ `#include` scanning
  - 128-bit **`mix64`** hash mixer (`mulq` / `mul`+`umulh`)
- **Zero-dependency C libraries**:
  - **[sJson](https://github.com/seregonwar/sJson)**: Arena-backed JSON parser & serializer for pipeline manifests, CAS metadata, and run reports.
  - **[slibz](https://github.com/seregonwar/slibz)**: High-throughput multi-threaded `.slz` artifact archiver (LZ4 + block deduplication) backing the Content-Addressable Store (CAS).
- **Minimal Build Times & Footprint**:
  - Critical-path DAG scheduler with CPU-slot and RAM-budget admission control.
  - Merkle-DAG action keys combining command, environment, upstream outputs, input hashes, and transitive C/C++ `#include` graphs (`scan_c_deps`).
  - Built-in content-addressed compiler cache (`fastci cc -- cc ...`) supporting GCC, Clang, and MSVC flags.
  - Chrome Trace / Perfetto timeline export (`--trace`), structured JSON reports (`--report`), GitHub Step Summary Markdown (`--summary`), and GitHub Actions workflow generation (`fastci emit-gha`).

## Quick Start

```bash
git clone --recursive https://github.com/seregonwar/FastCi.git
cd FastCi
```

### Build with Fil-C (Linux x86_64 / aarch64)

```bash
CC=/path/to/filc/build/bin/clang \
cmake -S . -B build-filc -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_ASM_COMPILER=/path/to/filc/build/bin/clang
cmake --build build-filc -j
ctest --test-dir build-filc --output-on-failure
```

### Build with Native Toolchain (Linux / macOS / Windows)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## CLI Usage

```bash
fastci run fastci.json --trace trace.json --report report.json --summary summary.md
fastci validate fastci.json
fastci plan fastci.json
fastci cc --cache .fastci/cas -- cc -O2 -Iinclude -c src/core/arena.c -o arena.o
fastci hash src/core/hash.c
fastci pack include headers.slz --codec lz4
fastci unpack headers.slz out_dir
fastci cache stats --cache .fastci/cas
fastci cache gc --cache .fastci/cas --max-mb 1024
fastci emit-gha fastci.json --out .github/workflows/pipeline.yml
fastci bench --size-mb 16
fastci version
```

## Licensing

FastCi is dual-licensed:

- **Open Source**: GNU General Public License v3.0 (`GPL-3.0-only`) — see [`LICENSE`](LICENSE).
- **Commercial**: `LicenseRef-FastCi-Commercial` — see [`LICENSE-COMMERCIAL.md`](LICENSE-COMMERCIAL.md).

Copyright (c) 2026 Seregon.
