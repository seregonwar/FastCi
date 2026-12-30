# fastci-ffi (Rust)

Safe, zero-dependency Rust bindings for the FastCi compiler-cache C ABI
(`fastci_ffi` shared library, ABI version 1).

## Build and test

Build FastCi with `-DFASTCI_BUILD_FFI=ON` (default) and point Cargo at the
directory containing `libfastci_ffi.so` / `libfastci_ffi.dylib` /
`fastci_ffi.lib` or `libfastci_ffi.dll.a`:

```bash
FASTCI_FFI_LIB_DIR=$PWD/build cargo test \
  --manifest-path bindings/rust/fastci-ffi/Cargo.toml
```

At runtime the loader must find the shared library. On Linux/macOS the test
build adds an rpath, or set `LD_LIBRARY_PATH`/`DYLD_LIBRARY_PATH`; on Windows
put the directory containing `fastci_ffi.dll` on `PATH`.

## Usage

```toml
[dependencies]
fastci-ffi = { path = "../FastCi/bindings/rust/fastci-ffi" }
```

```rust
use fastci_ffi::{ExecOptions, FastCi, VerifyMode};

fn main() -> Result<(), fastci_ffi::Error> {
    let fastci = FastCi::new()?;
    let mut opts = ExecOptions::default();
    opts.cache_dir = Some("target/fastci-cache".into());
    opts.verify_mode = VerifyMode::Sample;

    let result = fastci.exec(
        &["cc", "-c", "hello.c", "-o", "hello.o"],
        &opts,
    )?;
    println!("hit={} exit={}", result.cache_hit, result.exit_code);

    let summary = fastci.summary(Some("target/fastci-cache".as_ref()))?;
    println!("calls={} hits={}", summary.calls, summary.hits);
    Ok(())
}
```

- `FastCi::new()` verifies ABI version 1 (`Error::IncompatibleAbi`).
- `FastCi::exec()` returns `ExecResult`; non-zero compiler exit codes are
  successful calls (`exit_code`), while non-OK FastCi statuses return
  `Error::Status { status, status_text, message }`.
- `FastCi::summary()` returns `Summary` with up to 8 `ReasonCount` entries.
- `ExecOptions` controls cache directory, remote CAS URL/token/signing key,
  read-only mode, verify mode, verbose logging and cache disabling.
- `FastCi` is stateless and `Send + Sync`.
