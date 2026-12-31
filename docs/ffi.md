# Native FFI, Python and Rust Bindings

FastCi ships an optional C ABI shared library (`libfastci_ffi.so` on Linux,
`libfastci_ffi.dylib` on macOS, `fastci_ffi.dll` on Windows) that exposes the
in-process compiler cache (`fastci wrap` / `CMAKE_C_COMPILER_LAUNCHER` engine)
and cache telemetry to native hosts and language runtimes.

The ABI is versioned (`FASTCI_FFI_ABI_VERSION 1`) and designed so other
languages can bind it with `ctypes`, `cgo`, Rust `extern`, P/Invoke, JNI/JNA or
a C/C++ host. The 64-bit struct layouts are frozen with `_Static_assert`
checks in `tests/test_ffi.c`, so layout changes require an ABI version bump
and matching Python/Rust updates:

- fixed-layout caller-owned result structs for `exec`/`summary` (no JSON
  parser needed in bindings),
- legacy JSON buffer helpers with truncation detection,
- heap-allocated JSON helpers with explicit ownership (`fastci_ffi_free`),
- strict argument validation before any compiler process is spawned,
- thread-safe, stateless calls (each caller owns its result storage).

## Build and Install

`FASTCI_BUILD_FFI` is enabled by default (`-DFASTCI_BUILD_FFI=ON`, disabled
automatically with `-DFASTCI_FUZZ=ON`):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
# Linux:   build/libfastci_ffi.so
# macOS:   build/libfastci_ffi.dylib
# Windows: build/Release/fastci_ffi.dll (or build-mingw/libfastci_ffi.dll)
cmake --install build --prefix /opt/fastci
```

The install rule places the CLI in `bin/`, the shared library in `lib/`
(`bin/` for Windows DLLs) and the headers in `include/fastci/`. Native release
archives also include the FFI development files: Linux/macOS archives ship
`libfastci_ffi.so`/`libfastci_ffi.dylib` under `lib/` plus `include/fastci/`,
and Windows archives ship `fastci_ffi.dll`, `fastci_ffi.lib` and
`include/fastci/`. The self-contained Fil-C archives are CLI-only (their C ABI
symbols use Fil-C's `pizlonated_` prefix and are not used by the Python/Rust
bindings). Release runs additionally attach the pure-Python wheel
(`fastci_ffi-*.whl`, which requires the native shared library separately), the
Rust crate (`fastci-ffi-*.crate`), an SPDX SBOM and `SHA256SUMS.txt`; the
workflow emits GitHub build-provenance and SBOM attestations for those assets
(see `docs/verification.md`).

The shared library hides internal symbols: only the `fastci_ffi_*` API is
exported (ELF version script, Mach-O exported-symbols list, Windows
`dllexport`). On Windows the DLL embeds the same UTF-8 active-code-page and
long-path manifest as the CLI.

## C ABI Reference (`include/fastci/ffi.h`)

### Metadata and lifecycle

| Function | Description |
| --- | --- |
| `fastci_ffi_abi_version()` | Returns `FASTCI_FFI_ABI_VERSION` (currently `1`). Bindings should reject a mismatch. |
| `fastci_ffi_version()` | FastCi version string (`"0.6.0"`), static storage. |
| `fastci_ffi_default_cache_dir()` | Default cache directory (env/CWD based), static/env storage. |
| `fastci_ffi_status_str(status)` | Human-readable text for a status code; `"unknown error"` for unknown values. |
| `fastci_ffi_free(ptr)` | Frees memory returned by the `*_json` helpers. `NULL` is a no-op. Always free with the same loaded library. |

Status codes use `fci_status_t` from `include/fastci/err.h` (`0 = FCI_OK`,
negative on error, e.g. `-3 = FCI_ERR_INVAL`, `-8 = FCI_ERR_LIMIT`).

### Structured exec: `fastci_ffi_ccache_exec_ex`

```c
fastci_ffi_ccache_opts_t opts;
fastci_ffi_ccache_opts_init(&opts); /* struct_size set, verify_mode = DEFAULT */
opts.cache_dir = "/tmp/fastci-cache";
opts.verify_mode = FASTCI_FFI_VERIFY_SAMPLE;

const char *argv[] = {"cc", "-c", "hello.c", "-o", "hello.o"};
fastci_ffi_ccache_result_t result;
int rc = fastci_ffi_ccache_exec_ex(&opts, 5, argv, &result);
if (rc != 0) {
    fprintf(stderr, "fastci: %s\n", result.error);
    return 1;
}
printf("exit=%d cache_hit=%d key=%s\n",
       result.exit_code, (int)result.cache_hit, result.key_hex);
```

Semantics and validation:

- `opts == NULL` means all defaults. Otherwise `opts->struct_size` must be at
  least `sizeof(fastci_ffi_ccache_opts_t)`. Use `fastci_ffi_ccache_opts_init()`
  so `verify_mode` defaults to `FASTCI_FFI_VERIFY_DEFAULT` (`-1`); a bare
  zero-initialized struct has `verify_mode == 0` (`FAST`).
- `verify_mode` must be `-1` (`DEFAULT`), `0` (`FAST`), `1` (`SAMPLE`) or `2`
  (`STRICT`). Any other value returns `FCI_ERR_INVAL` before spawning.
- `argc` must be `1..FASTCI_FFI_MAX_ARGC` (65,536), `argv` non-NULL and every
  `argv[i]` non-NULL. `result` must be non-NULL; it is zeroed and filled on
  every call.
- A compiler exiting non-zero is still `FCI_OK` (`status == 0`) with
  `result.exit_code` set to the compiler's exit code. A non-zero status is a
  FastCi/FFI error (`result.error` explains it).
- `result.cache_hit`/`remote_hit`/`distributed`/`cacheable` are 0/1 booleans;
  `key_hex` is 64 hex characters when a cache key was computed; `reason` is
  populated when the call ran uncached.

### Structured summary: `fastci_ffi_ccache_summary_ex`

`fastci_ffi_ccache_summary_ex(cache_dir, &summary)` reads
`<cache_dir>/stats.log` into `fastci_ffi_ccache_summary_t`. A NULL or empty
`cache_dir` selects the default cache directory. `top_reasons` holds up to 8
entries and `reason_count` is clamped to `0..8`.

### Legacy JSON buffer APIs

`fastci_ffi_ccache_exec()` and `fastci_ffi_ccache_summary()` accept a
caller-owned `result_json` buffer and return the status code:

- `result_json == NULL`, `result_cap == 0` or an empty argv returns
  `FCI_ERR_INVAL` without spawning a command.
- If the complete JSON fits (`strlen + 1 <= result_cap`), the exact valid JSON
  document and the underlying status are returned.
- If it does not fit, the function returns `FCI_ERR_LIMIT` and writes a minimal
  valid error object with `"status":-8`, `"truncated":true` and
  `"required_cap"` when that fits, otherwise an empty string. A partially
  written/invalid JSON document is never left in the buffer.
- JSON string values are UTF-8; quotes, backslashes and control characters are
  escaped, and invalid UTF-8 bytes are emitted as `\u00XX` so the output is
  always valid UTF-8 JSON.

### Heap JSON APIs

`fastci_ffi_ccache_exec_json()` and `fastci_ffi_ccache_summary_json()` are the
recommended APIs for managed runtimes:

- `result_json` must be non-NULL. On entry `*result_json` is set to `NULL` and
  `*result_len` (optional) to `0`.
- On success or FFI error status, `*result_json` is a complete NUL-terminated
  UTF-8 JSON document and `*result_len` is its byte length excluding the NUL.
  Invalid command arguments are reported inside the JSON and return code.
- If allocating the JSON fails the return status is `FCI_ERR_NOMEM` and
  `*result_json` stays `NULL`. Release successful results with
  `fastci_ffi_free()`.

JSON shapes match the structured fields: exec objects contain `status`,
`status_text`, `error`, `cache_hit`, `remote_hit`, `distributed`, `cacheable`,
`exit_code`, `total_ns`, `scan_ns`, `exec_ns`, `headers_hashed`, `tool_kind`,
`key_hex`, `reason`; summary objects contain `status`, `status_text`, `error`,
`calls`, `hits`, `remote_hits`, `misses`, `uncacheable`, `failed`,
`miss_exec_ns`, `hit_total_ns`, `direct_exec_ns`, `top_reasons`.

### Thread safety and ownership

The library holds no per-call mutable global state. Independent calls may run
concurrently from multiple threads as long as each caller supplies its own
output storage. Environment-derived defaults (`FASTCI_CACHE_DIR`,
`FASTCI_VERIFY_INPUTS`, ...) are read at call time; do not mutate the process
environment concurrently with FFI calls. `version()` and `status_str()` return
static strings; `default_cache_dir()` returns `getenv()`/static storage valid
until the environment changes. Results from the `*_json` functions are
caller-owned and must be freed with `fastci_ffi_free()` from the same library
instance (important with separate Windows C runtimes).

### Windows UTF-8 note

Windows applies `activeCodePage` from the **host executable's** manifest, not
from a loaded DLL. Python or Rust processes normally keep their ANSI code page
(for example 1252), but FastCi's core does not rely on it: every UTF-8 path,
argument, working directory and environment value is converted to UTF-16 at
the Win32 boundary and handled with wide APIs (`CreateFileW`,
`GetFileAttributesExW`, `FindFirstFileW`, `CopyFileW`, `MoveFileExW`,
`CreateDirectoryW`, `_wfopen`/`_wsopen_s`, `CreateProcessW`,
`GetCurrentDirectoryW`, `GetEnvironmentVariableW`, `GetEnvironmentStringsW`).
Non-ASCII cache directories, source/object paths, child executables, arguments
and environment overrides therefore work through the FFI without a UTF-8
manifest in the host. The native CLI and the C FFI test binary still embed the
manifest themselves for their own CRT and console output. Covered on Windows
by Python `test_unicode_cache_dir`, `test_unicode_compile_cache_paths`,
`test_unicode_child_executable_and_args` and Rust
`unicode_cache_dir_and_compile_paths`.

## Python Bindings

The Python package under `bindings/python` is stdlib-only (`ctypes`) and
supports Python 3.9+:

```bash
pip install ./bindings/python
# Or run from the repository:
export PYTHONPATH=bindings/python
export FASTCI_FFI_LIBRARY=/path/to/libfastci_ffi.so   # or .dylib / .dll
```

If `FASTCI_FFI_LIBRARY` is not set, the loader searches the package directory,
the installed `fastci` layout (next to the `fastci` executable and in
`<install_dir>/lib`, `<prefix>/lib` or `<prefix>/lib64`), then the platform
loader search path.

```python
from pathlib import Path
from fastci_ffi import FastCiFFI, VerifyMode

client = FastCiFFI()  # or FastCiFFI("/path/to/libfastci_ffi.so")
print("FastCi", client.version(), "ABI", client.abi_version)

cache = Path(".fastci/cache")
argv = ["cc", "-c", "hello.c", "-o", "hello.o"]

first = client.ccache_exec(argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE)
print(first.cache_hit, first.exit_code, first.key_hex)

second = client.ccache_exec(argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE)
assert second.cache_hit

summary = client.ccache_summary(cache)
print(summary.calls, summary.hits, summary.misses, summary.top_reasons)
```

High-level API:

- `FastCiFFI(library_path=None)` / `fastci_ffi.load(path=None)` — load a
  library instance, checking ABI version 1.
- Module-level helpers `version()`, `abi_version()`, `default_cache_dir()`,
  `status_str()`, `ccache_exec()`, `ccache_summary()`, `ccache_exec_json()`,
  `ccache_summary_json()` use a lazily loaded, thread-safe default client.
- `ccache_exec(argv, *, cache_dir=None, remote_url=None, remote_token=None,
  remote_sign_key=None, remote_read_only=False, verify_mode=VerifyMode.DEFAULT,
  verbose=False, disabled=False)` returns a frozen `CcacheResult` dataclass
  with booleans, timing fields, `tool_kind`, `key_hex` and `reason`. It raises
  `FastCiFFIError` for non-OK FastCi statuses (with `.status`, `.status_text`,
  `.error`, `.result`), while a non-zero compiler exit code is returned
  normally in `result.exit_code`.
- `ccache_summary(cache_dir=None)` returns `CcacheSummary` with `top_reasons`
  as `ReasonCount` tuples.
- `ccache_exec_json()` / `ccache_summary_json()` return the raw JSON string
  directly from the C helpers (error statuses are encoded in the JSON).
- Local validation raises `FastCiFFIArgumentError`; load failures raise
  `FastCiFFILibraryError`; ABI mismatches raise `FastCiFFIABIError`.
- `argv` accepts strings, `bytes` and path-like objects; paths are encoded
  with `os.fsencode`, NUL bytes are rejected, and the default client is safe to
  share across threads.

## Rust Bindings

`bindings/rust/fastci-ffi` is a zero-dependency safe wrapper over the
structured ABI:

```toml
[dependencies]
fastci-ffi = { path = "../FastCi/bindings/rust/fastci-ffi" }
```

Build with the library search directory and make the shared library visible at
runtime:

```bash
FASTCI_FFI_LIB_DIR=$PWD/build cargo build
FASTCI_FFI_LIB_DIR=$PWD/build LD_LIBRARY_PATH=$PWD/build cargo test
# Windows: add build\Release (containing fastci_ffi.dll) to PATH
```

```rust
use fastci_ffi::{ExecOptions, FastCi, VerifyMode};

let fastci = FastCi::new()?;
let mut opts = ExecOptions::default();
opts.cache_dir = Some("target/fastci-cache".into());
opts.verify_mode = VerifyMode::Sample;

let result = fastci.exec(&["cc", "-c", "hello.c", "-o", "hello.o"], &opts)?;
println!("hit={} exit={}", result.cache_hit, result.exit_code);
let summary = fastci.summary(Some("target/fastci-cache".as_ref()))?;
println!("calls={} hits={}", summary.calls, summary.hits);
```

`FastCi::new()` verifies ABI version 1 and returns `Error::IncompatibleAbi`
otherwise. Local validation failures return `Error::InvalidArgument`; non-OK
FastCi statuses return `Error::Status { status, status_text, message }`. The
`FastCi` handle is stateless and `Send + Sync`.

## Verification

The C ABI contract is covered by `tests/test_ffi.c` (`fastci_ffi_tests` in
CTest), Python by `bindings/python/tests/test_fastci_ffi.py`, and Rust by
`bindings/rust/fastci-ffi/tests/ffi.rs`. CI runs all three suites on Linux and
Python/Rust on Windows, in addition to sanitizer and Fil-C builds.
