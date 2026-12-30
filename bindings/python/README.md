# FastCi Python FFI bindings

Stdlib-only (`ctypes`) Python package for the FastCi compiler-cache C ABI.
Requires Python 3.9+ and the `fastci_ffi` shared library built with
`-DFASTCI_BUILD_FFI=ON` (default).

## Quick start

```bash
# Build FastCi (see repository README) then either install the package:
pip install ./bindings/python

# Or use it from the repository checkout:
export PYTHONPATH=bindings/python
export FASTCI_FFI_LIBRARY=/path/to/libfastci_ffi.so   # .dylib or .dll on macOS/Windows
```

On Linux/macOS the library is `build/libfastci_ffi.so` /
`build/libfastci_ffi.dylib`; on Windows it is
`build\Release\fastci_ffi.dll` (MSVC) or `build-mingw\libfastci_ffi.dll`
(MinGW). If `FASTCI_FFI_LIBRARY` is unset, the loader also looks next to an
installed `fastci` executable and in the system library search path.

```python
from fastci_ffi import FastCiFFI, VerifyMode

client = FastCiFFI()
print(client.version(), client.abi_version)

result = client.ccache_exec(
    ["cc", "-c", "hello.c", "-o", "hello.o"],
    cache_dir=".fastci/python-cache",
    verify_mode=VerifyMode.SAMPLE,
)
print("hit:", result.cache_hit, "exit:", result.exit_code)

summary = client.ccache_summary(".fastci/python-cache")
print(summary.calls, summary.hits, summary.misses, summary.top_reasons)
```

## API

- `FastCiFFI(library_path=None)` — load a library and verify ABI version 1.
- `load(path=None)` — same as `FastCiFFI(path)`.
- Module-level `version()`, `abi_version()`, `default_cache_dir()`,
  `status_str()`, `ccache_exec()`, `ccache_summary()`,
  `ccache_exec_json()`, `ccache_summary_json()` use a lazy thread-safe default
  client.
- `ccache_exec(argv, **options)` returns a frozen `CcacheResult`; raises
  `FastCiFFIError` for non-OK FastCi statuses. A compiler exiting non-zero is
  a successful call with `result.exit_code` set.
- `ccache_summary(cache_dir=None)` returns a `CcacheSummary` with
  `top_reasons` as `Tuple[ReasonCount, ...]`.
- `ccache_exec_json()` / `ccache_summary_json()` return the raw UTF-8 JSON
  documents from the C heap helpers.
- Exceptions: `FastCiFFIError` (FFI status error, with `.status`,
  `.status_text`, `.error`, `.result`), `FastCiFFIArgumentError` (local
  validation), `FastCiFFILibraryError`, `FastCiFFIABIError`,
  `FastCiFFIProtocolError`.

`argv` entries and paths may be `str`, `bytes` or `os.PathLike`; NUL bytes are
rejected. Calls are safe to use from multiple threads.

## Tests

```bash
PYTHONPATH=bindings/python \
FASTCI_FFI_LIBRARY=$PWD/build/libfastci_ffi.so \
FASTCI_TEST_CC=gcc \
python3 -m unittest discover -s bindings/python/tests -v
```
