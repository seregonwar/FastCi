# FastCi v1.0 Persisted and Wire Contracts

This document freezes the versioned formats that FastCi v1.0 reads, writes,
or serves. It is normative for the fields, byte layouts, limits, and
compatibility rules below. Validation is fail-closed: an unsupported,
mismatched, truncated, or malformed format is rejected as an error or treated
as a clean cache miss; it is never reinterpreted as the current version and
never produces a partial restore.

All multi-byte integers in binary formats are little-endian. Digests are
BLAKE3-256 (32 raw bytes, rendered as 64 lowercase hexadecimal characters).
CRC fields use CRC32C (Castagnoli). Paths stored in binary/index formats are
UTF-8 byte strings without embedded NUL bytes unless a format explicitly says
otherwise.

## Compatibility Policy

| Contract | Current version | Accepted | Rejected / handled as miss |
| --- | --- | --- | --- |
| Pipeline manifest (`fastci.json`) | `"version": "1"` | `"1"` or absent (legacy v1 default) | any other value, non-string version, oversized document |
| Compiler direct-mode manifest | `FCDM` v3 | magic `FCDM`, version 3, strict framing | magic/version/framing/CRC mismatch (including old/new versions); rewritten on next successful compile |
| Statcache (`statcache.bin`) | `FCS2` v5 | magic `FCS2`, version 5, strict framing | any magic/version/framing/CRC mismatch; whole accelerator file discarded |
| Local CAS action metadata | JSON schema `1` | exactly schema 1 with all 11 required fields and exact types | missing/wrong schema, unknown fields, wrong types, invalid digests/base64, truncated/oversized metadata; clean miss |
| Remote CAS compiler action metadata | schema `1`, kind `cc-action-v1` | exact schema/kind/field types and 64-hex digests | mismatch, malformed JSON, bad hex/count; clean miss |
| Distributed input-tree archive | `FCIA` v1 | magic `FCIA`, version 1, flags 0, strict canonical entries | magic/version/flags/count/framing/order/path/budget mismatch; validation error |
| Remote CAS HTTP protocol | v1 route/header grammar | exact routes, HTTP/1.1 framing, headers in this document | malformed framing/header/route/auth; clear HTTP error or clean client miss |
| FFI C ABI | `FASTCI_FFI_ABI_VERSION 1` | v1 symbols, layouts, JSON field names, `struct_size >= sizeof(v1)` | smaller `struct_size`, unknown enum values, version mismatch in bindings |

An incompatible layout or semantic change requires a new format/protocol
version or ABI version; entries at unknown older or future versions are not
migrated silently. Cache metadata and statcache files are accelerators and can
always be discarded/rebuilt. All size/count/path limits are hard upper bounds;
violations return a limit/parse/unsupported error and never partially load or
write the record.

## Pipeline Manifest (`fastci.json`) v1

The root must be a JSON object parsed by the in-tree sJson parser. The JSON
document must be at most `FCI_MAX_MANIFEST_BYTES` (8 MiB) as enforced by both
`fci_manifest_load()` and `fci_manifest_parse_mem()`.

- `version`: optional; when present it must be the JSON string `"1"`.
  Missing version is accepted as legacy v1 and reported as `"1"`. Non-string
  values fail with `FCI_ERR_PARSE`; `"0"`, `"2"`, `"0.5.0"`, `""`, and any
  other string fail with `FCI_ERR_UNSUP`.
- Root fields: `name` (string), `cache_dir` (string), `verify_inputs`
  (`"fast" | "sample" | "strict"`), `remote_cache` (string URL),
  `remote_read_only` (bool), `workers` (1..256, larger values clamp to 256),
  `max_ram_mb` (positive integer), `env` (object, <= 128 entries, string,
  integer, or bool values), and required `jobs` (array or object map).
- Job fields: `id` (string, required unless supplied as object-map key),
  `name`, `cwd`, direct `cmd` array or `shell` string, `toolchain_cmd`,
  `needs`, `inputs`, `critical_inputs`, `outputs`, `scan_deps`/`scan_c_deps`,
  `include_dirs`/`search_dirs`, `lang`, `verify_inputs`, `env`, `matrix`,
  `cpu_slots` (1..256), `mem_mb`/`ram_mb` (1..1048576), `retries` (0..10),
  `timeout_ms` (>= 0), `weight` (1..1000000), `cache` (bool), and
  `allow_failure` (bool).
- Limits: `FCI_MAX_JOBS` 1024 total jobs; `FCI_MAX_MATRIX_COMBOS` 256
  combinations per matrix; `FCI_MAX_DEPS_PER_JOB` 64; `FCI_MAX_ARGS` 512;
  `FCI_MAX_ENV` 128; `FCI_MAX_OUTPUTS` 64; `FCI_MAX_INPUTS` 128; variable
  expansion is capped at 4 MiB per expanded string and 64 MiB per parse.
- Relative input/output paths are validated (`fci_path_is_safe_rel`), output
  overlaps are canonicalized and rejected, duplicate job IDs and cycles are
  rejected (`FCI_ERR_PARSE` / `FCI_ERR_CYCLE` / `FCI_ERR_UNSAFE`).
- Unknown JSON fields are ignored by the runtime parser; writers should emit
  only v1 fields. They are not a version-negotiation mechanism.

## Compiler Direct-Mode Manifest (`FCDM`) v3

Files are stored under `<cache>/manifests/<2-hex>/<hash>.man` and may also be
exchanged through Remote CAS. The complete record is CRC32C-protected, and the
loader requires exact consumption of the file (no trailing bytes). A valid
manifest must satisfy all checks below.

Header (88 bytes):

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | magic `FCDM` (LE u32 `0x4D444346`) |
| 4 | 4 | version = `3` |
| 8 | 4 | `dir_count` (0..1024) |
| 12 | 4 | `file_count` (1..4096) |
| 16 | 32 | `combined_digest` (BLAKE3-256 of dependency contents) |
| 48 | 4 | CRC32C over bytes `[0, len)` with bytes `[48, 52)` treated as zero |
| 52 | 4 | reserved, written as zero |
| 56 | 32 | statcache `sample_key` |

Directory record (24 bytes fixed + `plen` bytes), repeated `dir_count` times:

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | `plen` (1..4095) |
| 4 | 1 | `exists` (0/1, written as boolean byte) |
| 5 | 1 | `has_nh` bits: `0x01` name hash present, `0x02` was-hot at save |
| 6 | 2 | reserved, written as zero |
| 8 | 8 | `mtime_ns` (i64) |
| 16 | 8 | `nh` order-independent directory name hash |
| 24 | `plen` | directory path bytes (no NUL, no `..` substring) |

File record (96 bytes fixed + `plen` bytes), repeated `file_count` times:

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | `plen` (1..4095) |
| 4 | 8 | `size` |
| 12 | 8 | `mtime_ns` (i64) |
| 20 | 8 | `ctime_ns` (i64) |
| 28 | 8 | `inode_id` |
| 36 | 8 | `change_id` |
| 44 | 4 | statcache record `flags` |
| 48 | 16 | `sample_mac` (128-bit keyed sample MAC) |
| 64 | 32 | file `digest` (BLAKE3-256) |
| 96 | `plen` | absolute/normalized file path bytes (no NUL, no `..`) |

Total size is at most 4 MiB (`CC_MAN_MAX_BYTES`). The loader rejects wrong
magic/version, out-of-range counts, bad/whole-record CRC, truncated headers or
records, embedded NULs, `..` paths, and trailing garbage. Old (v1/v2) or future
manifests are ignored and regenerated; they never authorize a hit.

## Statcache (`statcache.bin`, `FCS2`) v5

`statcache.bin` is an acceleration file keyed by path; it is not the source of
truth for cache keys. Header (48 bytes):

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | magic `FCS2` (LE u32 `0x32534346`) |
| 4 | 4 | version = `5` |
| 8 | 4 | `count` (1..65536) |
| 12 | 4 | CRC32C over bytes `[16, len)` |
| 16 | 32 | random per-cache `sample_key` |

Record (96 bytes fixed + `plen` bytes), repeated `count` times:

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | `plen` (1..4095) |
| 4 | 8 | `size` |
| 12 | 8 | `mtime_ns` (i64) |
| 20 | 8 | `ctime_ns` (i64) |
| 28 | 8 | `inode_id` |
| 36 | 8 | `change_id` (NTFS USN on Windows, 0 on POSIX) |
| 44 | 4 | `flags`: bit 0 `HAS_MAC`, bit 1 `EXACT_META`, bits 2..15 reserved (must be 0), bits 16..31 caller user flags |
| 48 | 16 | `sample_mac` (128-bit keyed BLAKE3-256 sample tag) |
| 64 | 32 | full-file BLAKE3-256 `digest` |
| 96 | `plen` | path bytes (no embedded NUL) |

The file is at most 16 MiB (`SC_MAX_FILE`) and the loader requires
`scan_off == len` after exactly `count` complete records. Wrong magic/version,
count out of range, CRC mismatch, truncated header/record, trailing garbage,
reserved flag bits, embedded path NUL, or path length out of range discards the
entire file and starts with a fresh random key. Record flags are versioned with
this format; old records are never reinterpreted. The sample MAC domain tag is
`fci-sc-mac-v1`; files up to 4 KiB are covered in full, larger files cover
1 KiB head, middle, tail, and key-derived interior windows.

## Local CAS Layout and Action Metadata Schema 1

A local CAS root contains:

- `objects/<2-hex>/<64-hex>.slz` - compressed action archive (opaque slibz
  container; maximum archive size `FCI_MAX_ARCHIVE_BYTES` = 2 GiB).
- `meta/<2-hex>/<64-hex>.json` - action metadata for the action key.
- `blobs/<2-hex>/<64-hex>.blob` - content-addressed raw blob (key equals
  BLAKE3 of the bytes).
- `tmp/` - uniquely named atomic staging/extract directories and files.

`<2-hex>` is the first two lowercase hex characters of the 32-byte key. Action
keys are 256-bit digests rendered as 64 lowercase hex characters. Metadata
files are read with a 4 MiB cap; cached stdout/stderr are each capped at
256 KiB before base64 encoding.

Action metadata is a JSON object with **schema 1**, exactly these 11 fields
(closed object; unknown fields and duplicate/missing fields are rejected):

| Field | JSON type | Constraint |
| --- | --- | --- |
| `schema` | integer | exactly `1` |
| `job_id` | string | required (may be empty) |
| `exit_code` | integer | signed 32-bit integer range |
| `duration_ns` | integer | `>= 0` |
| `timestamp_ms` | integer | `>= 0` |
| `has_archive` | boolean | required |
| `archive_blake3` | string | `""` when `has_archive=false`; 64 lowercase hex BLAKE3-256 of the `.slz` when `true` |
| `archive_bytes` | integer | `> 0` when `has_archive=true`; `0` when `false` |
| `logical_bytes` | integer | `>= 0`; `0` when `has_archive=false` |
| `stdout_b64` | string | valid standard padded base64 (empty allowed) |
| `stderr_b64` | string | valid standard padded base64 (empty allowed) |

All fields are required and JSON types must match exactly (integers, not
floats/strings; booleans, not numbers). Validation failures, bad archive
digest, corrupt archive, or archive extract failures are a clean cache miss
(`FCI_OK` with `hit = false`, no workspace output or stdio restored). When
`has_archive=true` the `.slz` BLAKE3 is verified before extraction and archive
paths are checked for safe relative paths.

## Remote CAS Protocol v1

Schemes: `http://host[:port][/prefix]`, `https://...` (TLS via system curl
with a `0600` auth config), and `file:///path` (atomic local-file backend).
HTTP uses HTTP/1.1 with Keep-Alive pooling and strict RFC 9110/9112 framing:
Transfer-Encoding/chunked, conflicting or duplicate/malformed Content-Length,
obs-fold, bare CR/LF, NUL bytes in headers, and bodies on GET/HEAD are rejected
before route dispatch; PUT requires Content-Length (`411` otherwise). Server
responses close on framing errors and are bounded by per-request deadlines.
HTTP body transport and server PUT/GET caps are 256 MiB
(`RC_MAX_BODY_BYTES`); action metadata readers enforce a 16 MiB cap
(`RC_MAX_META_BYTES`); header block buffer is 16 KiB (`RC_HDR_BUF_MAX`).

Routes (exact lowercase 64-hex digest; query strings, uppercase, traversal, or
unknown prefixes are rejected):

| Method | Route | Meaning |
| --- | --- | --- |
| GET | `/healthz` | unauthenticated `{"status":"ok","service":"fastci-remote-cas","version":"<software>"}` |
| GET | `/metrics` | authenticated JSON counters (when auth configured) |
| GET/HEAD/PUT | `/ac/<64-hex>` | action metadata JSON (schema 1; `cc-action-v1` for compiler actions) |
| GET/HEAD/PUT | `/cas/<64-hex>` | compressed `.slz` action archive |
| GET/HEAD/PUT | `/blobs/<64-hex>` | raw blob whose BLAKE3 equals `<64-hex>` |

Headers and on-wire rules:

- `Authorization: Bearer <token>` is required on all routes except `/healthz`
  when a token is configured. Read-only tokens may GET/HEAD but PUT returns
  `403`; read-only servers reject PUT with `403`.
- `X-FastCi-Blake3`: 64 lowercase hex characters. On PUT it is optional for
  `/ac`/`/cas` (validated and matched against the body when present) and always
  enforced for `/blobs` (`BLAKE3(body) == route hex`). GET responses carry it
  for the served content. Clients re-hash downloads against the requested key
  or metadata digest and never trust a header/sidecar over the key.
- `X-FastCi-Action-Mac`: 64 lowercase hex characters. When a signing key is
  configured, `/ac` PUT requires this MAC and it is `keyed-BLAKE3(secret,
  "fastci-ac-mac-v1" || action_key_hex || metadata_bytes)`; malformed or wrong
  MAC returns `400`/`403`. File backends use optional `.b3` and `.mac` sidecars
  with the same semantics.
- `Content-Type` is `application/json` for `/ac` and
  `application/octet-stream` for `/cas`/`/blobs`. Clients send
  `User-Agent: FastCi/<version>`; servers send `Server: FastCi/<version>`.
- Compiler remote action manifests use JSON schema `1` and kind
  `cc-action-v1`: `out_count` matches the length of `outputs[]`; each entry has
  boolean `present` and, when present, 64-hex `blake3`; `has_stdout`/
  `has_stderr` booleans gate optional 64-hex `stdout_blake3`/`stderr_blake3`.
  Any schema/kind/type/hex/count mismatch is rejected as a clean miss/error.
- There is no separate numeric HTTP protocol-version header in v1. The path
  grammar, header names, and JSON schemas above are the v1 wire contract; the
  `/healthz` `version` field is informational software version, not a
  compatibility gate. A future incompatible protocol must use a new route
  prefix/format (unknown routes return `404`) and clients degrade cleanly.
- `file://` layout is `<root>/ac/<2>/<hex>.json`, `<root>/cas/<2>/<hex>.slz`,
  `<root>/blobs/<2>/<hex>.blob`, with optional matching `.b3`/`.mac` sidecars.
  All remote reads are size-bounded and regular-file checked.

## Distributed Input-Tree Archive (`FCIA`) v1

`FCIA` is the deterministic archive used for distributed archive-mode inputs.

Header (16 bytes): magic `FCIA` at 0, version u32 = `1` at 4, entry count u32
at 8, flags u32 = `0` at 12.

Entry (12 bytes fixed + path + data), repeated `count` times in strictly
ascending canonical relative-path order:

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 2 | `path_len` (1..255) |
| 2 | 2 | entry flags = `0` |
| 4 | 8 | `data_len` |
| 12 | `path_len` | canonical UTF-8 relative path using `/` |
| 12+`path_len` | `data_len` | regular-file bytes |

Limits: at most `FCI_DIST_ARCHIVE_MAX_FILES` (4096) entries, path length
`< FCI_DIST_ARCHIVE_PATH_MAX` (256), payload total at most 64 MiB
(`FCI_DIST_ARCHIVE_MAX_BYTES`, or a smaller caller budget). Paths reject empty
components, `.`/`..`, leading/trailing `/`, `\`, `:`, control/NUL bytes, odd
characters, DOS device names, trailing dot/space, case-insensitive duplicate
or file-vs-directory collisions; entries must be strictly sorted and the
buffer must end exactly after the last entry. Invalid archives return an error
before materializing files; symlink/path traversal is rejected on unpack.

## FFI C ABI v1

The shared library (`libfastci_ffi`/`fastci_ffi.dll`) exports the symbols in
`include/fastci/ffi.h` and reports `FASTCI_FFI_ABI_VERSION == 1` through
`fastci_ffi_abi_version()`. Bindings must reject any version other than `1`.
Within ABI v1, existing exported symbols, struct layouts, and JSON field names
remain compatible; new symbols may be added. Any layout or semantic change to
existing structs/fields requires a new ABI version.

64-bit (LP64 and LLP64) frozen layout contract (also statically asserted in
`tests/test_ffi.c` and `tests/test_cases_*.c`):

| Type | Size | Key offsets |
| --- | ---: | --- |
| `fastci_ffi_ccache_opts_t` | 56 | `struct_size` 0, `cache_dir` 8, `remote_read_only` 40, `verify_mode` 44, `verbose` 48, `disabled` 52 |
| `fastci_ffi_ccache_result_t` | 752 | `status` 0, `exit_code` 4, `cache_hit` 8, `headers_hashed` 16, `total_ns` 24, `tool_kind` 48, `key_hex` 72, `reason` 137, `error` 201, `status_text` 713 |
| `fastci_ffi_reason_count_t` | 72 | `reason[64]` 0, `count` 64 |
| `fastci_ffi_ccache_summary_t` | 1200 | `status` 0, `reason_count` 4, `calls` 8, `status_text` 80, `error` 112, `top_reasons` 624 |

Validation and compatibility rules:

- `fastci_ffi_ccache_opts_t.struct_size` must be at least
  `sizeof(fastci_ffi_ccache_opts_t)`. Smaller/nonzero values fail with
  `FCI_ERR_INVAL` and a clear `struct_size` error before spawning anything.
  Larger values are accepted for forward compatibility: only the v1 prefix is
  read and trailing extension fields are ignored. `fastci_ffi_ccache_opts_init()`
  sets `struct_size` and `verify_mode = FASTCI_FFI_VERIFY_DEFAULT (-1)`.
- `verify_mode` must be `-1` (default), `0` (fast), `1` (sample), or `2`
  (strict); other values fail with `FCI_ERR_INVAL`. `argc` must be
  `1..FASTCI_FFI_MAX_ARGC` (65,536), `argv` non-NULL, every entry non-NULL;
  invalid inputs never spawn a command.
- Structured results are caller-owned and zeroed before filling; `status`
  mirrors the `fci_status_t` return (`0 = FCI_OK`, negative on error, including
  `FCI_ERR_INVAL = -3`, `FCI_ERR_LIMIT = -8`). `reserved` is always 0.
- Caller-buffer JSON APIs return `FCI_ERR_LIMIT` with a minimal valid
  `{"status":-8,"truncated":true,...}` document on truncation (or empty string
  if even that does not fit) and never leave a partial JSON document. Heap JSON
  APIs return ownership to the caller via `fastci_ffi_free()` and always emit
  complete JSON except on allocation failure or NULL output pointer.
- JSON documents are UTF-8 with full escaping of quotes, backslashes and
  control bytes; invalid UTF-8 bytes are escaped as `\u00XX`. Document shapes
  are frozen as documented in `docs/ffi.md`: exec (`status`, `status_text`,
  `error`, `cache_hit`, `remote_hit`, `distributed`, `cacheable`, `exit_code`,
  `total_ns`, `scan_ns`, `exec_ns`, `headers_hashed`, `tool_kind`, `key_hex`,
  `reason`) and summary (`status`, `status_text`, `error`, `calls`, `hits`,
  `remote_hits`, `misses`, `uncacheable`, `failed`, `miss_exec_ns`,
  `hit_total_ns`, `direct_exec_ns`, `top_reasons`).

Migration guidance: existing v0.x cache files at older versions are discarded
and rebuilt; v1.0 writers emit only the versions above. A future format change
must bump the relevant magic/version or add a new schema/ABI version and
update this document plus the mismatch/compatibility tests before shipping.
