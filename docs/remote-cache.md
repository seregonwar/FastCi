# FastCi Remote CAS Guide

Ephemeral CI runners (GitHub Actions, GitLab CI, Buildkite, LocalCI) discard local disk caches between jobs. FastCi's **Remote CAS** shares compressed `.slz` artifacts, compiler-cache entries, and action metadata across runners. Downloaded blobs and archives are always verified locally with **BLAKE3-256**; unsigned `/ac` action metadata is trusted unless `FASTCI_REMOTE_SIGN_KEY` is configured, in which case its keyed-BLAKE3 MAC is verified and the server enforces signed `/ac` uploads.

## Supported Backends

| Scheme | Transport | Best For |
| --- | --- | --- |
| `http://host:port[/prefix]` | Native C17 POSIX/Winsock2 HTTP/1.1 with **Keep-Alive connection pooling** + `TCP_NODELAY` | Private VPCs, LAN build farms, self-hosted runners, sidecar containers |
| `https://host[:port][/prefix]` | TLS via system `curl` (`0600` Bearer auth config file) | Internet-facing GitHub Actions / GitLab CI runners behind Nginx, Caddy, or ALB |
| `file:///mnt/shared-cache` | Atomic local filesystem writes | NFS / EFS / SMB / Docker named volumes |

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
