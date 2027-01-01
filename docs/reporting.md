# Reporting, Metrics & Workspace Analysis

FastCi provides read-only local reporting commands for inspecting cache
effectiveness, exporting metrics to monitoring systems, and analyzing a
workspace before generating or changing a manifest. None of these commands
modify cache or workspace files; missing or empty cache state yields zero
values and empty entry lists.

## Local cache report (`fastci report`)

```bash
fastci report [--cache-dir DIR] [--top N] [--json]
```

- `--cache-dir DIR` / `--cache DIR`, or `FASTCI_CACHE_DIR`, or default
  `.fastci/cache`.
- `--top N` limits heaviest-entry and near-hit lists (default `10`, range
  `1..1000`).
- `--json` emits compact JSON (otherwise a human-readable text report).

The report contains:

- **Compiler cache stats**: calls, local hits, remote hits, misses,
  uncacheable and failed counts, hit rate, miss/direct/hit timings, total
  execution time, estimated time saved, uncacheable reason histogram and a
  per-tool breakdown.
- **Heaviest cache entries**: top `N` entries across CAS archives
  (`objects/` + metadata), CAS blobs (`blobs/`) and direct-mode manifests
  (`manifests/`). Each entry has `type` (`archive`/`blob`/`manifest`), `key`
  (filename stem), `size_bytes` and `meta_bytes` (metadata included for
  archives). `entries_total`, `bytes_total`, and per-type counts are also
  reported; `entries_truncated` is true when a per-root scan cap is hit.
- **Near-hit candidates**: direct-mode manifests (`FCDM` v3) that have at
  least one changed/missing input and at least 50% of recorded inputs still
  unchanged; items include `key`,
  `inputs_total`, `inputs_unchanged`, `inputs_changed`, `inputs_missing`,
  `similarity` and the lexicographically first `changed_path`. Invalid or
  corrupt manifests are counted in `manifests_invalid`; bounded scans set
  `near_hits.truncated`.

Estimated time saved is shared by `fastci stats`, `fastci report` and
`fastci metrics`: `hits = local_hits + remote_hits`; when there are both hits
and misses, `max(0, hits * (miss_exec_ns / misses) - hit_time_ns)` with
saturating arithmetic.

## Prometheus and OTLP metrics (`fastci metrics`)

```bash
fastci metrics [--cache-dir DIR] [--format prometheus|otel-json]
```

- `--cache-dir DIR` / `--cache DIR` (default `FASTCI_CACHE_DIR` or
  `.fastci/cache`).
- `--format prometheus` (default) emits Prometheus text exposition format
  0.0.4 with LF line endings; `--format otel-json` emits OpenTelemetry OTLP
  JSON metrics.

Collection reads `<cache_dir>/stats.log` and local CAS stats only, never
creates the cache directory, and emits deterministic output with no
timestamps.

Prometheus metrics (with `cache_dir` labels and escaped label values):

- `fastci_cache_calls_total`
- `fastci_cache_hits_total` (local hits only)
- `fastci_cache_remote_hits_total`
- `fastci_cache_misses_total`
- `fastci_cache_uncacheable_total`
- `fastci_cache_failed_total`
- `fastci_cache_miss_exec_ns_total`
- `fastci_cache_hit_time_ns_total`
- `fastci_cache_direct_exec_ns_total`
- `fastci_cache_time_saved_ns_total`
- `fastci_cache_cas_entries`
- `fastci_cache_cas_archive_bytes`
- `fastci_cache_cas_meta_bytes`
- `fastci_cache_cas_total_bytes`
- `fastci_cache_uncacheable_reasons_total{cache_dir="...",reason="..."}`

The OTLP JSON document uses `resourceMetrics`/`scopeMetrics` with resource
attributes `service.name=fastci`, `service.version`, and
`fastci.cache_dir`; the scope is `fastci`/`<version>`. Counters use cumulative
sums and point-in-time CAS sizes use gauges; int64 values are encoded as
proto3 strings (`asInt`).

Example:

```bash
fastci report --top 20
fastci report --cache-dir /var/cache/fastci --json > cache-report.json
fastci metrics --format prometheus | curl --data-binary @- http://pushgateway:9091/metrics/job/fastci
fastci metrics --cache-dir /var/cache/fastci --format otel-json > otel-metrics.json
```

## Workspace analysis (`fastci init --json`)

```bash
fastci init [--dir DIR] [-o fastci.json] [--force] [--json]
```

`fastci init` discovers build systems and project markers in the workspace:
CMake, Make (including Linux kernel trees), Meson, Ninja, Cargo, Go, Zig,
Python (`pyproject.toml` / `requirements.txt`), `package.json` scripts, Maven,
Gradle, .NET (`.sln`/`.csproj`), Swift and Xcode.

Generated manifests are refined per ecosystem:

- Linux kernel trees (root `Makefile` with `VERSION`/`PATCHLEVEL`/`SUBLEVEL`,
  `Kconfig`, `arch`, `kernel`, `scripts` and `include`) get a single
  `linux-kernel-build` job that runs an out-of-tree
  `make O=.fastci-kernel-build defconfig` build; kernel source directories are
  inputs and `.fastci-kernel-build` is the cached output.
- CMake, Make, Meson and Ninja jobs hash their build descriptors and C/C++
  source/header/assembly globs with generated build directories excluded.
  CMake also tracks nested `CMakeLists.txt` and `cmake` modules; Make tracks
  `*.mk` includes.
- Cargo, Go, Zig, Python and JavaScript steps hash lockfiles/toolchain/config
  markers and source globs, excluding generated or environment trees such as
  `target`, `zig-out`/`.zig-cache`, `__pycache__`, virtualenvs, `node_modules`,
  `dist` and `build`. Cargo also hashes nested `Cargo.toml` files.
- Maven, Gradle, .NET and Swift jobs declare per-module output directories
  (`target`, `build`, `bin`/`obj`, `.build`) and hash the matching module
  descriptors, source trees and Java/Kotlin/C# source globs.
- If unordered suggested jobs would claim overlapping outputs (for example
  Cargo `target/release` and Maven `target` in the same workspace), the later
  overlapping outputs are dropped so the manifest remains valid and that step
  falls back to log-only caching.
- Suggested test steps without declared inputs/outputs (for example `ctest`,
  `cargo test`, `go test`, `mvn test`, `dotnet test`, `swift test`,
  `make test` and `meson test`) stay uncacheable rather than guessing unsafe
  cache keys; opaque builds such as Xcode stay uncacheable.
- Without `--force`, an existing `fastci.json` is loaded and analyzed in
  place and reported as `"Analyzed existing manifest ... (not modified)"`;
  it is never overwritten. Use `--force` to regenerate the manifest from
  fresh discovery.
- `--json` is a read-only analysis mode: it prints the structured report and
  **never writes or modifies `fastci.json`** (the existing-manifest guard is
  skipped, and no manifest is generated).
- Human output includes the detected ecosystems/files, workspace size
  counts, existing FastCi stats when present, per-step cacheability verdicts
  with reasons, and the heuristic impact estimate.

`--json` report fields:

- `version`: `"1"`
- `workspace`: analyzed workspace root
- `manifest`: `{ "present": bool, "path": string|null }`
- `detected`: `{ "ecosystems": string[], "files": string[] }`
- `stats`: `{ source_files, source_bytes, workspace_files, workspace_bytes,
  build_files, existing_fastci_stats: { available, calls, hits, misses,
  uncacheable, miss_compile_ms, uncacheable_compile_ms } }`
- `steps`: array of `{ id, source ("manifest"|"suggested"), command,
  cacheable, reason, inputs, outputs, scan_deps }`, where `inputs`/`outputs`
  are counts and `scan_deps` is a boolean
- `cacheable_steps`, `uncacheable_steps`
- `estimate`: `{ method: "heuristic-v1", saved_ms_low, saved_ms_high,
  confidence ("low"|"medium"), basis }`

The estimate is a deterministic heuristic (integer milliseconds rounded to
100 ms, at least 100 ms when cacheable steps exist, zero when none do),
calibrated from existing FastCi stats when available and project size
otherwise. It is an estimate, not a benchmark; `basis` explains the inputs and
`confidence` is `medium` only with sufficient existing miss samples or project
size (>= 200 source files and >= 4 MiB source bytes), otherwise `low`.
