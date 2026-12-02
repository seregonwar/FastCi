# Upstream parity scenarios

FastCi does not vendor the ccache or sccache repositories. Their full suites
assert implementation-specific storage counters and server protocols, so
running them unchanged would mostly test an adapter. Instead, this directory
imports the **compile scenarios** those projects exercise and checks the
behavior a cache must never get wrong:

1. a cold run matches a direct compiler run exactly (exit code, stdout,
   stderr, and every declared artifact);
2. deleting the outputs and running again produces a cache hit with
   byte-identical artifacts;
3. invocations FastCi intentionally does not model are uncacheable both times
   and still match the direct compiler (no false hits).

`parity.py` is stdlib-only and runs on Linux/macOS (and in Git Bash/MSYS with a
POSIX compiler). The Linux CI job runs it with gcc and clang.

```bash
python3 tests/upstream/parity.py --fastci ./build/fastci --cc gcc
python3 tests/upstream/parity.py --fastci ./build/fastci --cc clang
```

## Provenance

The scenarios are adapted from:

- ccache `test/suites/base.bash`, `direct.bash`, `depend.bash`,
  `color_diagnostics.bash` (https://github.com/ccache/ccache, GPL-3.0-or-later);
- sccache `tests/integration` (https://github.com/mozilla/sccache,
  Apache-2.0), which covers the same wrapper contract from the Rust side.

The harness contains command lines and expected behavior, not copied source.
The implicit `-o` derivation was found by running ccache's `base` suite against
FastCi: `fastci cc gcc -c foo.c` was passed through as "no -o output". It is now
covered by both `test_implicit_object_output_cached` and the `implicit -o`
scenario here.

## Adding a scenario

Add an entry to `SCENARIOS` with the compiler arguments, the artifact names
relative to the working directory, and whether FastCi is expected to cache it.
Every artifact is compared byte-for-byte against the direct compiler run; for
cacheable scenarios the second run must report exactly one hit. If a scenario
is a deliberate conservative bail (for example `-x c`, `-S`,
`-fsyntax-only`, coverage side outputs, `-save-temps`), set
`cacheable: False` and keep the direct-output comparison. Do not mark a
scenario uncacheable to hide a missing feature without documenting the bail in
`docs/cache-safety.md`.

## Why not a submodule?

A submodule would force every clone and every CI checkout to download two large
repositories. The harness keeps the useful part (scenario coverage) small,
deterministic, and license-clean; the upstream projects remain the reference
when adding cases. For one-off discovery runs, clone ccache at a pinned commit
and point its `CCACHE` variable at a wrapper that forwards compile calls to
`fastci cc`; do not gate CI on its storage-counter assertions.
