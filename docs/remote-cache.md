# FastCi Remote CAS Guide

Ephemeral CI runners (GitHub Actions, GitLab CI, Buildkite, LocalCI) discard local disk caches between jobs. FastCi's **Remote CAS** shares compressed `.slz` artifacts, compiler-cache entries, and action metadata across runners. Downloaded blobs and archives are always verified locally with **BLAKE3-256**; unsigned `/ac` action metadata is trusted unless `FASTCI_REMOTE_SIGN_KEY` is configured, in which case its keyed-BLAKE3 MAC is verified and the server enforces signed `/ac` uploads.

## Supported Backends

| Scheme | Transport | Best For |
| --- | --- | --- |
| `http://host:port[/prefix]` | Native C17 POSIX/Winsock2 HTTP/1.1 with **Keep-Alive connection pooling** + `TCP_NODELAY` | Private VPCs, LAN build farms, self-hosted runners, sidecar containers |
| `https://host[:port][/prefix]` | TLS via system `curl` (`0600` Bearer auth config file) | Internet-facing GitHub Actions / GitLab CI runners behind Nginx, Caddy, or ALB |
| `file:///mnt/shared-cache` | Atomic local filesystem writes | NFS / EFS / SMB / Docker named volumes |
| `redis://[user[:password]@]host[:port][/prefix]` | Minimal RESP2 over plaintext TCP (fresh connection per operation) | Existing Redis infrastructure on a trusted network or behind a TLS tunnel |
| `s3://bucket[/prefix]?endpoint=http(s)://host[:port][&region=REGION]` | Path-style S3-compatible gateway; native HTTP or `curl` HTTPS; Bearer token only | Object-storage gateways that accept Bearer auth (no AWS SigV4) |

The base URL is selected by `--remote-cache URL`, `FASTCI_REMOTE_CACHE`, or
the `FASTCI_REMOTE_URL` alias (`FASTCI_REMOTE_CACHE` wins when both are set).
The alias is honored by `run`, `wrap`/`cc`, `doctor`, the `fastci <tool>`
launcher path and `dist-worker` (as the fallback for `FASTCI_DIST_CAS_URL`).

## Redis Backend (`redis://`)

```bash
export FASTCI_REMOTE_CACHE='redis://:secret@redis.internal:6379/team-a/fastci'
fastci run fastci.json
```

- Syntax: `redis://[user[:password]@]host[:port][/prefix]`, default port
  `6379`. Userinfo is percent-decoded and binary-safe: `:password` sends
  `AUTH password`, `user:password` sends `AUTH user password`, and a bare
  userinfo without `:` is treated as the password (`AUTH password`).
- If the URL carries no credentials, `FASTCI_REDIS_PASSWORD` and optional
  `FASTCI_REDIS_USERNAME` are used (control characters rejected). Query
  strings and fragments are rejected; prefixes must be safe segments
  (`[A-Za-z0-9._-]`, no `.`/`..`, under 512 bytes) and trailing `/` is
  ignored.
- Keys are `<prefix>/<kind>/<hex>` or `<kind>/<hex>` when no prefix is set,
  where `kind` is `ac`, `cas` or `blobs`. Values are binary-safe bulk
  strings; operations use `GET`/`SET`/`DEL`/`EXISTS`/`PING`, and a missing key
  is a clean miss, not an error.
- **Plaintext only**: Redis TLS is not linked and `rediss://` is rejected
  fail-closed. Use `redis://` only on a trusted network or through a TLS
  tunnel (stunnel/SSH/etc.).
- `FASTCI_REMOTE_SIGN_KEY` is not supported by this adapter and is rejected
  when configured; payload BLAKE3/integrity verification still applies.
- Uses a fresh TCP connection per operation (no Keep-Alive pool), absolute
  deadlines and the standard 16 MiB metadata / 256 MiB body caps.

## S3-Compatible Gateway (`s3://`)

```bash
export FASTCI_S3_ENDPOINT='https://s3-gateway.internal:9000'
export FASTCI_REMOTE_TOKEN='gateway-bearer-token'
export FASTCI_REMOTE_CACHE='s3://fastci-cache/team-a?region=us-east-1'
fastci run fastci.json
```

- Syntax: `s3://bucket[/prefix]?endpoint=http(s)://host[:port][&region=REGION]`.
  `endpoint` is required unless `FASTCI_S3_ENDPOINT` is set. Only `endpoint`
  and `region` query options are accepted; unknown options, duplicate options,
  endpoint base paths and fragments are rejected. `region` is validated
  (`[A-Za-z0-9-]`) for URL compatibility but is **not used** without SigV4.
- Path-style only: objects map to `/<bucket>[/<prefix>]/<kind>/<hex>` (no
  extension). Supports `GET`, `PUT`, `HEAD`, `DELETE` and `HEAD` bucket ping.
- `http://` endpoints use the native C17 socket transport; `https://` uses
  the system `curl` binary (same policy as `https://` CAS).
- Authentication is an optional `Authorization: Bearer <token>` from
  `FASTCI_REMOTE_TOKEN` / `--remote-token`. **AWS SigV4 is not implemented**:
  `AWS_ACCESS_KEY_ID`, `AWS_SECRET_ACCESS_KEY` and `AWS_SESSION_TOKEN` are not
  used, and native AWS S3 endpoints will return `403`. Point `endpoint` at a
  gateway that accepts a Bearer token (or an isolated trusted endpoint).
- `FASTCI_REMOTE_SIGN_KEY` action-metadata MAC signing is not persisted by
  this adapter and is rejected when configured; payload BLAKE3 verification
  still applies to every download.
- Fresh TCP/curl connection per operation, absolute deadlines, 16 MiB
  metadata / 256 MiB body caps, clean `404` misses, and exclusive local
  staging with oversized/failed downloads removed before returning.

## Safety Limits and Deadlines

- Downloads are staged exclusively and verified with **BLAKE3-256** (and the
  action metadata MAC when signing is configured) before committing locally;
  failed/oversized downloads are removed.
- Body transfers are capped at **256 MiB**, action metadata (`/ac`) at
  **16 MiB**, and response headers at **16 KiB**; requests exceeding a cap are
  rejected (`411`/`413`) or failed without committing.
- Every socket send/recv and HTTP response body uses absolute monotonic
  deadlines (default base 10000 ms, scaled with transfer size up to +60 s, and
  server idle/header deadlines). Slow or trickled header/body streams cannot
  hold a client or server worker indefinitely; the built-in server also
  rejects strict HTTP/1.1 framing ambiguity (TE+CL, duplicate/invalid
  Content-Length, obs-fold, bare CR/LF, NUL in headers) before route dispatch.
- Server PUTs commit through uniquely named staging files and atomic rename;
  quota pruning never counts or evicts in-flight `*.part`/`*.tmp.*` staging
  files.

## Running the Built-in Server (`fastci remote-serve`)

FastCi includes a zero-dependency, multi-threaded HTTP/1.1 Keep-Alive CAS server:

```bash
export FASTCI_REMOTE_TOKEN="<your-secret-token>"
fastci remote-serve \
  --host 0.0.0.0 \
  --port 8980 \
  --dir /var/cache/fastci \
  --workers 16 \
  --max-mb 20480
```

> **Security note**: Prefer `FASTCI_REMOTE_TOKEN` (and `FASTCI_REMOTE_READ_TOKEN` / `FASTCI_REMOTE_SIGN_KEY`) environment variables over CLI flags (`--token`, `--remote-token`), which are visible in `ps` before startup.

### Server Options

| Flag | Default | Description |
| --- | --- | --- |
| `--dir DIR` | `.fastci/remote-cas` | Persistent storage directory for `/ac`, `/cas`, and `/blobs`. |
| `--host IP` | `127.0.0.1` | Bind address (`0.0.0.0` for container/VPC exposure). |
| `--port PORT` | `8980` | TCP listening port (`0` selects an ephemeral port). |
| `--workers N` / `-j N` | `min(16, max(4, 2*CPUs))` | Bounded worker thread pool serving concurrent Keep-Alive connections (up to 64). |
| `--max-mb N` | `0` (unlimited) | Storage quota in MiB; automatically evicts oldest-`mtime` artifacts down to 85% when exceeded. |
| `$FASTCI_REMOTE_TOKEN` (fallback: `--token SECRET`) | unset | Requires `Authorization: Bearer <SECRET>` verified in constant time. Prefer the env var over `--token` to avoid `ps` exposure. |
| `$FASTCI_REMOTE_READ_TOKEN` (fallback: `--read-token SECRET`) | unset | Optional read-only token accepted for reads; `PUT` is rejected with `403 Forbidden`. |
| `$FASTCI_REMOTE_SIGN_KEY` (fallback: `--sign-key SECRET`) | unset | Enables keyed-BLAKE3 action-metadata MACs (`X-FastCi-Action-Mac`) and rejects unsigned/invalid `/ac` PUTs. |
| `--read-only` | off | Rejects all `PUT` requests with `403 Forbidden`. |
| `--max-requests N` | `0` (unlimited) | Stop accepting requests after `N` requests (useful for tests/one-shot servers). |

### Endpoints

- `GET /healthz` — Unauthenticated liveness/readiness check returning `{"status":"ok","service":"fastci-remote-cas","version":"..."}`.
- `GET /metrics` — Authenticated (when a token is configured) JSON telemetry:
  ```json
  {
    "requests": 1420,
    "hits": 980,
    "misses": 120,
    "puts": 318,
    "errors": 2,
    "bytes_rx": 184290304,
    "bytes_tx": 891244544,
    "storage_bytes": 512000000,
    "workers": 16
  }
  ```
- `GET / HEAD / PUT /ac/<64-hex>` — Action cache JSON metadata. `PUT` validates an optional `X-FastCi-Blake3` header when present; when signing is enabled the server requires and verifies `X-FastCi-Action-Mac`, and clients verify the MAC before trusting metadata.
- `GET / HEAD / PUT /cas/<64-hex>` — Compressed `.slz` artifact archives. `PUT` validates an optional `X-FastCi-Blake3`; clients verify the downloaded archive against `archive_blake3` from the action metadata.
- `GET / HEAD / PUT /blobs/<64-hex>` — Raw content-addressed blobs. `PUT` enforces `BLAKE3(body) == <64-hex>`; clients always re-hash downloaded blobs against the requested digest.

Object responses (`GET`/`HEAD` for `/ac`, `/cas`, and `/blobs`) currently use `Content-Type: application/octet-stream`; `/healthz`, `/metrics`, and error responses use `application/json`. Clients treat object bodies as opaque bytes.

## TLS Reverse Proxy Example (Caddy)

Place Caddy or Nginx in front of `fastci remote-serve` when exposing it over the internet to GitHub-hosted runners:

```caddyfile
cache.example.com {
    reverse_proxy 127.0.0.1:8980 {
        flush_interval -1
    }
}
```

Then verify connectivity from any runner or developer machine:

```bash
FASTCI_REMOTE_TOKEN="$SECRET" fastci doctor --remote-cache https://cache.example.com
```

## Security Best Practices

1. **Pull Request Isolation**: Always pass `--remote-read-only` (or set `FASTCI_REMOTE_READ_ONLY=1`) on untrusted `pull_request` workflows so forks receive cache hits from `main` without being able to upload poisoned entries.
2. **Scoped Tokens**: Configure separate write tokens for protected branch builds (`main` / release tags) and read-only tokens (or a `--read-only` mirror) for PR workflows.
3. **End-to-End BLAKE3 Integrity**: Even if a proxy or storage backend corrupts data in transit, FastCi clients reject any downloaded blob whose BLAKE3-256 hash does not match the requested digest and any archive whose hash does not match `archive_blake3` from the action metadata before committing it to local disk. `/ac` metadata is not content-addressed: configure the same `FASTCI_REMOTE_SIGN_KEY` on the server and clients to authenticate it with keyed-BLAKE3 MACs.
