# Using FastCi in GitHub Actions

FastCi integrates into existing GitHub Actions workflows with a single step — **without replacing GitHub Actions**. Use it to accelerate C/C++ (`CMake` + `Ninja`), Rust (`Cargo`), Java/Gradle, Go, Zig, Node/TS, or custom multi-stage DAG pipelines across Linux, macOS, and Windows.

## Quick Start

```yaml
- name: Setup FastCi
  uses: seregonwar/FastCi@v0.6.0
  with:
    cache-key-prefix: my-app
```

By default, the Action:
1. Downloads the matching prebuilt FastCi release binary (or builds from source when `version: source`) and verifies its SHA-256 digest against `SHA256SUMS.txt`.
2. Prepends `fastci` to `GITHUB_PATH` and exports `FASTCI_CACHE_DIR`.
3. Restores and saves the local CAS + Statcache v5 (`FCS2`) directory via `actions/cache@v4`.
4. Prints `fastci stats --json` once before the build. Add `- run: fastci stats --json` with `if: always()` as the last step to see the time saved in the [dashboard](dashboard.md); use `fastci report` for a local hit/miss/heaviest-entry/near-hit breakdown or `fastci metrics --format prometheus|otel-json` for monitoring export (see [reporting.md](reporting.md)).
5. By default configures the hybrid compiler-cache launchers: `CMAKE_C_COMPILER_LAUNCHER`, `CMAKE_CXX_COMPILER_LAUNCHER`, the CMake linker launchers and `RUSTC_WRAPPER` (set `enable-cmake-launcher: 'false'` / `enable-rustc-wrapper: 'false'` to opt out), plus Remote CAS environment variables (safe MSVC `link.exe`/`lld-link`/`cl` link-mode steps are cached fail-closed with unsupported options falling back directly). External dependency scanner hooks can be configured in a job step with `FASTCI_HOOKS_FILE` / `FASTCI_DEP_HOOK` (ccache) or manifest `hooks` / job `dep_hook` (DAG); see [hooks.md](hooks.md).

`fastci init` generated manifests follow the same hybrid default: CMake build jobs pass `-DCMAKE_C/CXX_COMPILER_LAUNCHER=fastci` and linker launchers (with `-G Ninja` when Ninja plus a compiler driver are on `PATH`), Cargo jobs set `RUSTC_WRAPPER=fastci`, and `cache_dir` is omitted so `FASTCI_CACHE_DIR`/`--cache-dir` applies. Clean warm runs restore the whole output from the DAG CAS; incremental edits rerun the job but the nested FastCi wrapper reuses unchanged translation units.

---

## Inputs

| Input | Default | Description |
| --- | --- | --- |
| `version` | `v0.6.0` | Release tag to install (e.g. `v0.6.0`, `latest`, or `source`). |
| `variant` | `auto` | Binary variant: `auto` (`native` everywhere), `native`, or `filc` (memory-safe Fil-C bundle on Linux `x86_64`/`aarch64`). |
| `cache-dir` | `${{ runner.temp }}/fastci-cache` | Local CAS + Statcache v5 (`FCS2`) storage directory (exported as `FASTCI_CACHE_DIR`). |
| `cache-enable` | `true` | Automatically restore/save `cache-dir` with `actions/cache@v4`. |
| `cache-key-prefix` | `fastci` | Prefix for the `actions/cache` key. |
| `verify-inputs` | `sample` | Statcache v5 (`FCS2`) verification mode (`fast`, `sample`, or `strict`), exported as `FASTCI_VERIFY_INPUTS`. |
| `remote-cache` | `""` | Optional Remote CAS URL, exported as `FASTCI_REMOTE_CACHE` (`FASTCI_REMOTE_URL` is also accepted by the CLI). Schemes: `http://`, `https://`, `file://`, plaintext `redis://` (RESP2), and path-style S3-compatible gateway `s3://bucket[/prefix]?endpoint=http(s)://...` (Bearer token only, no AWS SigV4); see [remote-cache.md](remote-cache.md). |
| `remote-token` | `""` | Optional Bearer token for Remote CAS, exported as `FASTCI_REMOTE_TOKEN` (always pass via `${{ secrets.* }}`). |
| `remote-read-only` | `""` | Force read-only Remote CAS (`true`/`false`). When empty, automatically sets `FASTCI_REMOTE_READ_ONLY=1` on `pull_request` events! |
| `enable-cmake-launcher` | `true` | Export `CMAKE_C_COMPILER_LAUNCHER`, `CMAKE_CXX_COMPILER_LAUNCHER`, `CMAKE_C_LINKER_LAUNCHER` and `CMAKE_CXX_LINKER_LAUNCHER` as `fastci` for hybrid DAG + compiler caching; set `false` to opt out. |
| `enable-rustc-wrapper` | `true` | Export `RUSTC_WRAPPER=fastci` for Cargo builds (hybrid DAG + compiler caching); set `false` to opt out. |
| `run-doctor` | `false` | Run `fastci doctor` after installation to print diagnostics. |

## Outputs

| Output | Description |
| --- | --- |
| `fastci-path` | Absolute path to the installed `fastci` binary. |
| `cache-dir` | Resolved local `FASTCI_CACHE_DIR` path. |
| `cache-hit` | `true` if an exact `actions/cache` hit occurred. |

---

## Recipe 1: CMake + Ninja (Linux, macOS & Windows)

```yaml
jobs:
  build:
    strategy:
      matrix:
        os: [ubuntu-latest, macos-latest, windows-latest]
    runs-on: ${{ matrix.os }}
    steps:
      - uses: actions/checkout@v4

      - uses: seregonwar/FastCi@v0.6.0
        with:
          enable-cmake-launcher: 'true'
          verify-inputs: sample
          cache-key-prefix: cmake

      - name: Configure & Build
        run: |
          cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
          cmake --build build --parallel
```

## Recipe 2: Rust / Cargo (`RUSTC_WRAPPER`)

```yaml
      - uses: seregonwar/FastCi@v0.6.0
        with:
          enable-rustc-wrapper: 'true'
          cache-key-prefix: cargo

      - run: cargo build --release
      - run: cargo test --release
```

## Recipe 3: Multi-Job DAG Pipeline + Shared Remote CAS (Safe for Fork PRs)

```yaml
      - uses: seregonwar/FastCi@v0.6.0
        with:
          variant: filc # Memory-safe Fil-C build on Linux
          remote-cache: ${{ vars.FASTCI_REMOTE_CACHE }}
          remote-token: ${{ secrets.FASTCI_REMOTE_TOKEN }}
          # remote-read-only defaults to true automatically on pull_request events!

      - name: Run FastCi DAG
        run: |
          fastci run fastci.json \
            --report fastci-report.json \
            --trace fastci-trace.json \
            --summary "$GITHUB_STEP_SUMMARY"
```

## Windows Runner Cost & Defender Notes

- Windows runners bill at **2x** the per-minute rate of Linux. FastCi reduces Windows build time via direct-spawn shell bypass (skipping `cmd.exe`), NTFS hardlink CAS staging, `FILE_FLAG_SEQUENTIAL_SCAN`, wide UTF-16 Win32 file/process APIs for Unicode paths, fail-closed MSVC link caching, and native **MASM64** SIMD kernels.
- FastCi **never** disables Windows Defender automatically. For trusted internal non-PR workflows only, you may opt in explicitly via `fastci emit-gha --unsafe-win-defender-exclude`, which always guards exclusions behind `github.event_name != 'pull_request'`.
- Corrupted local CAS entries are moved to `<cache>/quarantine/` and reported as a miss (self-healed by recompiling); `fastci cache clear` removes quarantine contents along with the cache.

## Release Channels and Nightly Prereleases

- Tagged releases are built from the requested tag after a preflight version/tag check and publish checksums, SPDX SBOM, attestations, Python wheel and Rust crate.
- The release workflow also runs daily at 02:00 UTC as a **change-gated nightly**: if `main` has no commits since the latest published release, every job is skipped; otherwise it publishes a unique prerelease `vX.Y.Z-nightly.<UTC-date>.<run>` (with its own tag target and assets/attestations). `workflow_dispatch` has an explicit nightly mode for testing.
- Keep using a pinned release tag in production; `v0.6.0` remains the current stable pin in this documentation.
