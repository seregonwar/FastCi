# Verification and hardening matrix

FastCi does not rely on a single oracle. Each tool below checks a different
class of high-impact bug; gating tools must be green before an official release.

## Gating checks (release blockers)

| Check | What it catches | Where |
|---|---|---|
| ASan + UBSan | out-of-bounds, use-after-free, leaks in test paths, integer/UB | CI `native-linux` clang asan-ubsan, macOS asan |
| Fil-C | memory-safety violations at runtime on real builds | CI `filc-linux` x86_64/aarch64 |
| MSVC + MinGW GCC/Clang | Windows path/PAL/compiler-specific behavior | CI `native-windows`, `native-mingw` |
| Mutation engine | stale cache hits, side outputs, env/toolchain invalidation | `fastci_mutations --seed random` |
| libFuzzer smoke | parser/framing crashes (manifest, statcache, dep_scan, HTTP routes, distributed HTTP head, hook registry/output JSON) | CI clang job (10 s/target); weekly `Fuzzing` workflow in `.github/workflows/fuzz.yml` runs 300 s/target on schedule with a persisted corpus |
| FFI ABI + bindings | C ABI layout/argument/truncation/concurrency, Python ctypes wrapper, Rust crate | `fastci_ffi_tests` (CTest), `bindings/python/tests`, `bindings/rust/fastci-ffi` in CI |
| Contract mismatch tests | unsupported/mismatched manifest, FCDM, FCS2, CAS metadata, FCIA and FFI versions are rejected, never reinterpreted (`docs/CONTRACTS.md`) | C/FFI contract regression tests in `tests/test_cases_*.c` and `tests/test_ffi.c` |
| Upstream parity corpus | direct-vs-cached compiler contract (ccache/sccache scenarios) | `tests/upstream/parity.py` |
| cppcheck | project-source warnings: null checks, leaks, portability | CI `static-analysis` |
| Platform matrix | tiered support and explicit non-goals vs CI/release coverage | `SUPPORT.md` (Linux x64/aarch64 native + Fil-C, macOS ARM64, Windows x64 MSVC/MinGW) |
| CodeQL `security-extended` | taint, injection, memory and API misuse | `.github/workflows/codeql.yml` |
| ThreadSanitizer (distributed scheduler + HTTP service) | data races in scheduler, worker/connection pools and transport state | target-level gate for distributed feature |

CodeQL findings are uploaded to the repository Security tab. A release requires
no new high/critical CodeQL alerts; lower-severity alerts are triaged with an
issue and either fixed or explicitly accepted.

## Advisory checks (run on demand / scheduled)

| Check | Role | Notes |
|---|---|---|
| Clang Static Analyzer | path-sensitive null/undefined findings | weekly/manual advisory workflow `.github/workflows/analysis-advisory.yml` runs `clang-tidy` (`clang-analyzer-*`, `bugprone-*`, `performance-*`, `portability-*`) on project sources and uploads reports; known false positives in third-party and analyzer-unfriendly loops are triaged before promoting to a gate |
| GCC `-fanalyzer` | interprocedural use-after-free/leaks | noisy on Windows-API abstractions; advisory |
| Valgrind memcheck | uninitialized reads/leaks on Linux unit subsets | weekly/manual advisory workflow `.github/workflows/analysis-advisory.yml` runs a manifest/CAS unit subset under memcheck and uploads the report; too slow for the full suite, run on changed subsystems |
| Semgrep / Infer / PVS-Studio | additional rule sets | evaluate per release; no blanket suppressions |
| Safe C (`safecc`) | ownership/borrow/null/race checker | see below; not yet a gate for the existing codebase |

## Safe C

Safe C is a Clang fork that enforces ownership and memory-safety annotations
(`_Owned`, `_Nullable`, `__counted_by`, `_Guarded_by`, ...). It can be used in
check-only mode:

```bash
safecc -fsyntax-only -Iinclude file.c
```

The current FastCi sources predate Safe C annotations and use many patterns it
rejects (unrestricted `free`, C library calls, globals, `__unsafe` boundaries).
Therefore it is **not** wired as a blanket gate: doing so would either require a
large annotation port or blanket `__unsafe`, which would prove nothing.

Adoption rule: new isolated modules (for example the distributed scheduler and
transport) must be written in the Safe C subset where practical and checked with
`safecc -fsyntax-only` when `safecc` is available. A module can be promoted to a
release gate only when it passes without module-wide `__unsafe`. Any `__unsafe`
block must name the invariant it relies on and have a test for that invariant.

## High-impact bug classes and their gates

| Class | Primary gates |
|---|---|
| False cache hit / wrong object | mutation engine, upstream parity, ASan/UBSan, distributed result hash/capability tests |
| Cache corruption / partial output | statcache/CAS concurrency tests, GC stress, ASan/UBSan |
| Path traversal / unsafe extraction | path safety tests, segment-aware `..` checks, strict directory walking, fuzzing, CodeQL |
| POSIX TOCTOU / symlink escape / non-regular input | descriptor-anchored `openat`/`unlinkat` removal, `O_NOFOLLOW`/`fstat` regular-file checks, `flock` locks, symlink-safety tests |
| Remote protocol memory corruption | framing storm + libFuzzer HTTP routes, absolute deadlines/size caps, CodeQL |
| Scanner bypass / stale dependency graph | language-form regressions, opacity (`has_opaque_dep`) fail-closed tests, archive token-paste/macro scanner tests, libFuzzer `fuzz_dep_scan` |
| Auth bypass / token misuse | remote CAS auth tests, constant-time compare, CodeQL |
| Deadlock / hang | per-test ctest timeouts, TSan scheduler tests, worker/scheduler deadline tests |
| Resource exhaustion | queue/body/size limits, prune stress, distributed scheduler limits |
| Windows-only path/encoding bugs | MSVC/MinGW jobs, long-path/Unicode tests, `-fanalyzer`/cppcheck advisory |

## Code scanning triage

- Third-party submodules (`third_party/slibz`, `third_party/sJson`) are excluded
  from CodeQL analysis by `.github/codeql/codeql-config.yml`; findings there are
  tracked upstream, not in FastCi's source. CodeQL no longer blanket-excludes
  `cpp/path-injection`, so path flows are reviewed with the rationale below.
- FastCi is a developer tool: manifest, compiler, archive, cache and output
  paths passed on the command line or by the invoked build are the user's own
  paths. CodeQL path-injection findings on those call chains are reviewed as
  trusted-input design, not dismissed blindly.
- HTTP-derived paths are validated before use: Remote CAS routes require a
  64-character lowercase hex digest and are assembled under the configured
  storage root; scheduler job ids/keys are parsed strictly and the request key
  is recomputed server-side.
- Files created by cache/RAS paths use exclusive creation with non-world-writable
  modes (`fci_open_temp_exclusive` / `rc_open_temp_exclusive`), and temporary
  modes are applied through the open descriptor rather than a later `chmod` by
  path.
- Two `cpp/user-controlled-bypass` findings on source-extension selection and
  URL-scheme validation are false positives (not authentication decisions) and
  are dismissed with a written rationale in the Security tab.
- Three `cpp/path-injection` findings on the exclusive temp-file helpers are
  dismissed after review: the path is the caller's explicit cache/build output
  or a route validated as 64-character hex, the temp suffix is generated
  internally, and `O_EXCL` plus mode 0644/0600 protects the create.

## Release Supply Chain

The release workflow (`.github/workflows/release.yml`) publishes verifiable
supply-chain metadata alongside every release:

- **Release assets** — native archives (which also contain the FastCi FFI
  shared library: `libfastci_ffi.so`, `libfastci_ffi.dylib`, or
  `fastci_ffi.dll`), the Python wheel (`fastci_ffi-*.whl`), the Rust crate
  (`fastci-ffi-*.crate`), and `fastci-sbom.spdx.json`.
- **`SHA256SUMS.txt`** — SHA-256 checksums for every release file in `dist`
  (archives, wheel, crate, SBOM), sorted by basename. It is generated after the
  artifacts are downloaded and the SBOM is produced, and excludes itself.
- **SPDX SBOM** - an SPDX JSON SBOM of the source tree generated with
  `anchore/sbom-action` in a read-only, isolated job with pinned actions on a
  clean checkout before checksums and attestations.
- **Nightly prereleases** - the workflow also runs daily at 02:00 UTC and
  publishes `vX.Y.Z-nightly.<date>.<run>` only when `main` has commits since
  the latest published release (all jobs skip otherwise); `workflow_dispatch`
  has an explicit nightly mode. Tags containing `-` are marked prerelease.
- **Release hardening** - dispatch tags are validated in preflight and the
  requested tag is checked out; `install.sh` copies only FastCi libraries,
  preserves unrelated prefix files and installs headers; `install.ps1` fails
  when `fastci version` fails; source builds through `action.yml` fail if the
  FFI library is missing; `FASTCI_FUZZ` instruments `slz` and `fastci_sjson`.
- **GitHub artifact attestations** — SLSA build provenance
  (`actions/attest-build-provenance@v2`) and SBOM (`actions/attest-sbom@v2`,
  predicate type `https://spdx.dev/Document/v2.3`) attestations covering all
  release assets. They use short-lived OIDC credentials via job-scoped
  `id-token: write` and `attestations: write` permissions; no long-lived
  signing secrets are stored.

Verify a downloaded release with the GitHub CLI (`gh`):

```bash
# 1. Verify all release assets match SHA256SUMS.txt
#    (run in a directory containing every release asset)
sha256sum -c SHA256SUMS.txt

# 2. Verify build provenance for an asset (default predicate)
gh attestation verify fastci-v0.6.0-linux-x86_64-native.tar.gz \
  --repo seregonwar/FastCi

# 3. Verify the SPDX SBOM attestation for an asset
gh attestation verify fastci-v0.6.0-linux-x86_64-native.tar.gz \
  --repo seregonwar/FastCi \
  --predicate-type https://spdx.dev/Document/v2.3
```

The same `gh attestation verify` command works for the wheel, crate, SBOM, and
`SHA256SUMS.txt`. A passing verification confirms the asset's digest is bound
to this repository's release workflow; it does not assert that the code is free
of vulnerabilities.

## Suppression policy

- Suppress **only** third-party code by path (`--suppress='*:*third_party*'` for
  cppcheck). Do not suppress a project warning because it is inconvenient.
- A project suppression/NOLINT must include a one-line reason and, if not
  immediately fixed, a tracking issue.
- CodeQL lower-severity false positives are dismissed in the Security tab with a
  reason; high/critical findings are never dismissed without a fix or a written
  threat-model justification.

## Local commands

```bash
# cppcheck (same invocation as CI)
cmake -S . -B build-static -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DFASTCI_TESTS=OFF
cppcheck --project=build-static/compile_commands.json \
  --enable=warning,performance,portability --inline-suppr \
  --suppress='*:*third_party*' --error-exitcode=1 -q

# scheduler race gate
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS='-fsanitize=thread -g' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=thread' -DFASTCI_TESTS=ON
cmake --build build-tsan --target fastci_dist_tests
setarch "$(uname -m)" -R ./build-tsan/fastci_dist_tests
```

In WSL, ASan/UBSan runs can also need `setarch "$(uname -m)" -R`; use it for
`fastci_dist_http_tests` and `fastci_dist_worker_tests` when the runtime is
unstable without it.
