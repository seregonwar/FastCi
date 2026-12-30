# Security Policy

## Supported Versions

| Version | Supported |
| --- | --- |
| `0.5.x` / `main` | Yes |

## Security Architecture & Threat Model

FastCi is engineered as a hardened C17 + Assembly CI/CD execution engine designed to process repository manifests, source files, and shared Remote CAS artifacts safely.

### 1. Memory Safety & Compiler Hardening
- **Linux Fil-C builds** (`x86_64` and `aarch64`) compile the C codebase (including vendored `sJson` and `slibz`) with **Fil-C** (**InvisiCaps + FUGC**), validated on every CI push with `FUGC_VERIFY=1`. **Scope boundary**: Fil-C memory safety applies to the C code only — the optional hand-written assembly kernels (`src/asm/*.s`, ~2.4k LOC per target / ~7.3k LOC across all architectures) execute outside Fil-C's pointer-capability model. Build with `-DFASTCI_ASM=OFF` for a 100% pure Fil-C memory-safe binary using the portable C fallback kernels.
- **Native builds** (Linux GCC/Clang, macOS ARM64, Windows MSVC + MASM64) enforce `-Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wformat=2 -fstack-protector-strong` (`/W4 /WX` on MSVC) and CI runs AddressSanitizer + UndefinedBehaviorSanitizer (`FASTCI_SANITIZE=ON`) builds on Linux `x86_64` and macOS `arm64`.
- **Continuous fuzzing**: `fuzz/` contains libFuzzer harnesses covering manifest parsing (`fuzz_manifest`), Statcache v5 (`FCS2`) binary loading (`fuzz_statcache`), multi-language dependency scanning (`fuzz_dep_scan`), HTTP CAS routes / path validation / glob matching (`fuzz_http_route`), and distributed HTTP request handling (`fuzz_dist_http`). CI runs a 10-second-per-target smoke pass on every push; the scheduled `Fuzzing` workflow (`.github/workflows/fuzz.yml`) runs weekly and on demand with Clang ASan/UBSan, a persisted corpus, 180 seconds per target by default (configurable up to 600), and uploads crash artifacts on failure.

### 2. Path Traversal & Archive Safety
- Every manifest path (`cwd`, `inputs`, `critical_inputs`, `outputs`, `scan_deps`, `include_dirs`) and archive member is validated with `fci_path_is_safe_rel()` to reject absolute paths, Windows drive prefixes (`C:`), and `..` traversal segments.
- `fastci remote-serve` validates every CAS URI strictly against `/(ac|cas|blobs)/[0-9a-f]{64}` before constructing any storage path, and enforces strict RFC 9112 HTTP/1.1 request framing (rejecting `Transfer-Encoding`, duplicate/malformed/overflowing `Content-Length`, whitespace before `:`, obs-fold, bare CR/LF, NUL bytes, and unexpected `GET`/`HEAD` bodies, always closing the connection on framing errors).

### 3. Cache Integrity & Pull Request Isolation
- **Mandatory cryptographic verification**: Every downloaded Remote CAS archive is verified locally against its expected **BLAKE3-256** digest before being committed into the local cache or restored to the workspace.
- **Read-only PR mode**: Untrusted pull requests should ALWAYS run with `--remote-read-only` (or `FASTCI_REMOTE_READ_ONLY=1` / `remote-read-only: true` in `seregonwar/FastCi`) so forks can consume cache hits from `main` without pushing untrusted artifacts into the shared cache.
- **Constant-time Bearer authentication**: `fastci remote-serve` and `fastci dist-serve` compare `Authorization: Bearer` tokens in constant time. **Pass tokens via environment variables** (`FASTCI_REMOTE_TOKEN`, `FASTCI_REMOTE_READ_TOKEN`, `FASTCI_REMOTE_SIGN_KEY`, `FASTCI_DIST_TOKEN`, `FASTCI_DIST_CAS_TOKEN`) rather than CLI flags (`--token` / `--remote-token`), which are visible in `ps` before process startup; `https://` clients pass Bearer tokens to `curl` via `0600` temporary config files rather than process command lines.
- **Statcache v5 (`FCS2`) tamper detection**: `statcache.bin` format v5 records `(size, mtime_ns, ctime_ns, inode_id, change_id)` plus a 128-bit keyed BLAKE3-256 sample MAC (random per-cache 32-byte key stored in the header; files up to 4 KiB are covered in full, larger files sample 1 KiB head/mid/tail windows plus a key-derived secret interior window). Recently modified files (within 2 s) verify the sample MAC before any `fast` metadata-only hit. `--verify-inputs strict` or per-job `"critical_inputs"` re-hash the full file with BLAKE3-256. A header CRC32C covers the serialized payload on load; corrupt or version-mismatched files are discarded.

### 4. Windows Defender Policy
- FastCi **never** modifies Windows Defender exclusions automatically.
- `fastci emit-gha` keeps Windows Defender enabled by default. The opt-in `--unsafe-win-defender-exclude` flag always guards exclusions with `github.event_name != 'pull_request'` so untrusted PR code is never excluded from scanning.

### 5. Supply Chain & Release Verification
- Every GitHub Release publishes `SHA256SUMS.txt`. Both the `seregonwar/FastCi` GitHub Action (pinned to a release tag) and the official installer scripts (`scripts/install.sh`, `scripts/install.ps1`) verify SHA-256 checksums before unpacking or executing binaries.
- Release automation publishes an SPDX-formatted SBOM, the Python FFI wheel and Rust FFI crate, and GitHub artifact attestations (build provenance and SBOM predicates) for the release artifacts, so consumers can inspect dependencies and verify provenance with `gh attestation verify`.

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for security vulnerabilities.

1. Use **GitHub Private Vulnerability Reporting** on [`seregonwar/FastCi`](https://github.com/seregonwar/FastCi/security/advisories/new).
2. Include the FastCi version (`fastci version`), OS/architecture, minimal reproducer (manifest, archive, or fuzzer crash input), and impact assessment.

We aim to acknowledge reports within 48 hours and publish a fix and advisory promptly once verified.
