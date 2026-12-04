# FastCi Remote CAS Guide

Ephemeral CI runners (GitHub Actions, GitLab CI, Buildkite, LocalCI) discard local disk caches between jobs. FastCi's **Remote CAS** shares compressed `.slz` artifacts, compiler-cache entries, and action metadata across runners while enforcing mandatory local **BLAKE3-256** integrity verification on every download.

## Supported Backends

| Scheme | Transport | Best For |
| --- | --- | --- |
| `http://host:port[/prefix]` | Native C11 POSIX/Winsock2 HTTP/1.1 with **Keep-Alive connection pooling** + `TCP_NODELAY` | Private VPCs, LAN build farms, self-hosted runners, sidecar containers |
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
| `--read-only` | off | Rejects all `PUT` requests with `403 Forbidden`. |

### Endpoints

- `GET /healthz` — Unauthenticated liveness/readiness check returning `{"status":"ok","service":"fastci-remote-cas","version":"..."}`.
- `GET /metrics` — Authenticated (when `--token` is set) JSON telemetry:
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
- `GET / HEAD / PUT /ac/<64-hex>` — Action cache JSON metadata (with `X-FastCi-Blake3` verification).
- `GET / HEAD / PUT /cas/<64-hex>` — Compressed `.slz` artifact archives (with `X-FastCi-Blake3` verification).
- `GET / HEAD / PUT /blobs/<64-hex>` — Raw content-addressed blobs.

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
3. **End-to-End BLAKE3 Integrity**: Even if a proxy or storage backend corrupts an archive in transit, FastCi clients reject any blob whose local BLAKE3-256 hash does not match the expected digest before committing it to local disk.
