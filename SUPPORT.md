# FastCi Platform Support

This document defines the official **v1.0 platform support matrix** and the
explicit non-goals. A platform is **supported** only when it is built, tested
and (for native CLI/FFI releases) packaged in CI on every pull request and
release; everything else is either best-effort or unsupported.

## Tier 1: supported platforms

| Platform | Build / test toolchains in CI | Native release archive | CLI | FFI shared library + Python/Rust bindings |
| --- | --- | --- | --- | --- |
| Linux x86_64 (glibc) | GCC release, Clang ASan+UBSan, Fil-C (`FUGC_VERIFY=1`) | `linux-x86_64-native`, `linux-x86_64-filc` | Yes | Native archive only (Fil-C is CLI-only) |
| Linux aarch64 (glibc) | GCC release (native runner), Fil-C (`FUGC_VERIFY=1`) | `linux-aarch64-native`, `linux-aarch64-filc` | Yes | Native archive only (Fil-C is CLI-only) |
| macOS ARM64 (Apple Silicon) | Apple Clang release + ASan/UBSan, Python/Rust FFI tests | `macos-arm64-native` | Yes | Yes (`libfastci_ffi.dylib` + headers) |
| Windows x86_64 | MSVC + MASM64, MinGW-w64 GCC (MSVCRT/UCRT), MinGW-w64 Clang (UCRT), Python/Rust FFI tests | `windows-x86_64-native` | Yes | Yes (`fastci_ffi.dll` + import library + headers) |

All supported platforms are exercised for unit/integration tests, compiler
caching, dependency scanning, local CAS/quarantine, manifest contracts,
distributed scheduler/HTTP tests and FFI bindings as applicable. The GitHub
Action (`action.yml`) is smoke-tested on Linux x64 (native + Fil-C), macOS
ARM64 and Windows x64 for each published release.

### Feature notes by platform

- **Windows x86_64**
  - Filesystem/cache/process APIs use UTF-16 wide Win32 calls; Unicode paths
    work from any host active code page.
  - MSVC `cl.exe` compilation and safe `link.exe` / `lld-link.exe` / `cl.exe`
    link-mode caching are supported fail-closed. Incremental links, `/MAP`,
    `/DEBUG:FASTLINK`, `/PDBSTRIPPED`, `/ORDER`, signing/assembly options,
    unknown options and unresolved default libraries deliberately run direct
    (uncached). `clang-cl` link mode remains direct pass-through.
  - Statcache v5 (`FCS2`) uses NTFS USN change tracking to detect same-tick
    edits.
  - Hook `command[0]` must be a real PE/`.com` executable or resolvable PATH
    name; `.cmd`/`.bat` shell shims are intentionally not executed.
- **Linux x86_64/aarch64**
  - Native archives include the FFI shared library and headers; Fil-C archives
    are CLI-only self-contained bundles (runtime libraries bundled, no FFI).
  - POSIX locks use `flock` (advisory; some network filesystems may relax lock
    semantics).
  - ASan/UBSan runs on Linux x86_64; Fil-C runs on both x86_64 and aarch64.
- **macOS ARM64**
  - Apple Clang release and ASan/UBSan builds, Mach-O ARM64 assembly kernels,
    upstream ccache/sccache parity scenarios and FFI tests run in CI.
  - The default Xcode SDK/toolchain is fingerprinted through compiler identity,
    environment (`DEVELOPER_DIR`, `SDKROOT`, `MACOSX_DEPLOYMENT_TARGET`) and
    hashed inputs.

### Remote cache and distributed features

- `file://` and built-in HTTP/HTTPS Remote CAS are supported on all Tier 1
  platforms. HTTPS uses the system `curl` executable at runtime.
- Redis adapter (`redis://` RESP2) is plaintext TCP only on all Tier 1
  platforms; `rediss://` is rejected fail-closed.
- S3-compatible gateway (`s3://?endpoint=...`, path-style) is available on all
  Tier 1 platforms; AWS SigV4 and signed-manifest MAC sidecars are not
  implemented and fail closed.
- `fastci dist-serve` / `dist-worker` are built and tested on Linux (including
  TSan) and covered by the shared test suite on the other Tier 1 platforms.

### Desktop dashboard and Fleet

The Rust/GPUI desktop dashboard (`tools/dashboard`, including `worker-net`) is
built and tested on Linux in CI. Prebuilt dashboard archives are published for
Windows x86_64, macOS ARM64 and Linux x86_64 by the dashboard release workflow;
the worker network protocol and tests are platform-independent Rust and run in
CI. Other platforms build the dashboard from source (best-effort).

## Best-effort / not release-gated

These platforms are not blocked by v1.0 compatibility promises and have no
CI or release artifacts:

- macOS x86_64 (Intel)
- Windows ARM64
- Linux musl (`musl-libc`), non-glibc embedded Linux, 32-bit x86/ARM
- FreeBSD, OpenBSD, NetBSD, Solaris/illumos
- Android, iOS, WebAssembly

Some POSIX code paths compile cleanly on BSD/macOS variants, but they are not
tested or supported until they are added to the CI matrix and release
packages.

## Runtime requirements

- **CLI**: C17 runtime; no external runtime dependencies for the native
  binary. HTTPS remote cache and release installers require `curl`; remote
  downloads verify `SHA256SUMS.txt`.
- **FFI**: C ABI v1 (see `docs/CONTRACTS.md` and `docs/ffi.md`). Python binding
  is pure `ctypes` (no third-party packages); Rust binding has zero runtime
  dependencies. Native release archives ship the shared library/import library
  and headers.
- **Hooks**: external dependency-scanner executables are invoked directly
  without a shell; see `docs/hooks.md`.
- **Unsupported/legacy formats**: unknown or older manifest/FCDM/FCS2/CAS/
  Remote CAS/FCIA versions are rejected or treated as clean misses as defined
  in `docs/CONTRACTS.md`; they are never reinterpreted silently.

## Reporting platform issues

Please include OS/architecture, `fastci version` and `fastci doctor --json`
output, plus the exact platform row from this matrix in issue reports.
