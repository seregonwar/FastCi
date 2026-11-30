#!/usr/bin/env python3
"""Raw-socket regression probes for FastCi issue #2.

Requires a built fastci executable. The current server is expected to reject
ambiguous HTTP request framing (400/501 or close without processing).
"""
from __future__ import annotations

import argparse
import socket
import subprocess
import tempfile
import time
from pathlib import Path


def reserve_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return int(sock.getsockname()[1])


def exchange(port: int, request: bytes) -> bytes:
    with socket.create_connection(("127.0.0.1", port), timeout=3) as sock:
        sock.settimeout(3)
        sock.sendall(request)
        chunks = []
        try:
            while True:
                data = sock.recv(4096)
                if not data:
                    break
                chunks.append(data)
                if b"\r\n\r\n" in b"".join(chunks):
                    # A response status line is enough to detect acceptance.
                    break
        except (socket.timeout, ConnectionResetError):
            pass
        return b"".join(chunks)


def status_line(response: bytes) -> bytes:
    return response.split(b"\r\n", 1)[0] if response else b""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--fastci", default="fastci")
    args = parser.parse_args()

    port = reserve_port()
    token = "fastci-audit-test-token"
    with tempfile.TemporaryDirectory(prefix="fastci-issue-2-") as tmp:
        proc = subprocess.Popen(
            [
                args.fastci, "remote-serve", "--host", "127.0.0.1",
                "--port", str(port), "--dir", str(Path(tmp) / "cas"),
                "--token", token, "--workers", "1",
            ],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                if proc.poll() is not None:
                    raise RuntimeError("fastci remote-serve exited before becoming ready")
                try:
                    with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                        break
                except OSError:
                    time.sleep(0.05)
            else:
                raise RuntimeError("timed out waiting for fastci remote-serve")

            cases = {
                "Transfer-Encoding plus Content-Length": (
                    b"GET /healthz HTTP/1.1\r\nHost: localhost\r\n"
                    b"Authorization: Bearer " + token.encode() +
                    b"\r\nTransfer-Encoding: chunked\r\nContent-Length: 0\r\n"
                    b"Connection: close\r\n\r\n0\r\n\r\n"
                ),
                "duplicate Content-Length": (
                    b"GET /healthz HTTP/1.1\r\nHost: localhost\r\n"
                    b"Authorization: Bearer " + token.encode() +
                    b"\r\nContent-Length: 0\r\nContent-Length: 5\r\n"
                    b"Connection: close\r\n\r\n"
                ),
                "malformed Content-Length": (
                    b"GET /healthz HTTP/1.1\r\nHost: localhost\r\n"
                    b"Authorization: Bearer " + token.encode() +
                    b"\r\nContent-Length: 5junk\r\n"
                    b"Connection: close\r\n\r\n"
                ),
            }
            failures = []
            for name, request in cases.items():
                response = exchange(port, request)
                status = status_line(response)
                if not (status.startswith(b"HTTP/1.1 400")
                        or status.startswith(b"HTTP/1.1 501")
                        or not response):
                    failures.append((name, status.decode("ascii", "replace")))
                    print(f"FAIL: {name}: server replied {status!r}")
                else:
                    print(f"PASS: {name}: rejected ({status.decode('ascii', 'replace') or 'connection closed'})")
            return 1 if failures else 0
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    raise SystemExit(main())
