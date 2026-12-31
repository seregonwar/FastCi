#!/usr/bin/env python3
"""Local dashboard: GitHub Actions runs and the time FastCi saved in them.

    python tools/dashboard/dashboard.py [--port 8787]

Needs Python 3.9+ and GitHub CLI 2.81+ (`gh auth login`). See docs/dashboard.md.
"""
import argparse
import json
import math
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

HERE = Path(__file__).resolve().parent
STATIC = {
    "/": (HERE / "index.html", "text/html; charset=utf-8"),
    "/app.js": (HERE / "app.js", "text/javascript; charset=utf-8"),
    "/style.css": (HERE / "style.css", "text/css; charset=utf-8"),
    "/logo.svg": (HERE.parents[1] / "assets" / "logo.svg", "image/svg+xml"),
}
CSP = ("default-src 'none'; script-src 'self'; connect-src 'self'; img-src 'self'; "
       "style-src 'self' https://fonts.googleapis.com; font-src https://fonts.gstatic.com; "
       "base-uri 'none'; form-action 'none'; frame-ancestors 'none'")

# ---- FastCi data in job logs ----

STAMP = r"^\ufeff?\d{4}-\d\d-\d\dT[\d:.]+Z "
RUN_LINE = re.compile(
    STAMP + r"FastCi \[(.*)\] (PASS|FAIL) \| wall=([\d.]+)ms saved=([\d.]+)ms"
            r" \| ok=(\d+) cached=(\d+) failed=(\d+) skipped=(\d+)")
STATS_LINE = re.compile(STAMP + r'(\{"cache_dir":.*\})\s*$')
ACTION_LINE = re.compile(STAMP + r"Download action repository 'seregonwar/FastCi@", re.I)
COUNTS = ("hits", "remote_hits", "misses", "uncacheable", "failed")
SECONDS = ("miss_compile_s", "estimated_saved_s")


def parse_stats(text):
    """One `fastci stats --json` line, or None if it is not a valid one."""
    try:
        raw = json.loads(text)
        stats = {k: int(raw[k]) for k in COUNTS}
        stats.update((k, float(raw[k])) for k in SECONDS)
        stats["reasons"] = {str(k): int(v) for k, v in raw["uncacheable_reasons"].items()}
        stats["cache_dir"] = str(raw["cache_dir"])
    except (ValueError, KeyError, TypeError, AttributeError, OverflowError):
        return None
    return stats if all(math.isfinite(stats[k]) for k in SECONDS) else None


def cache_delta(first, last):
    """What one job did, from two snapshots of the cumulative stats.log.

    `fastci stats` estimates  saved = avg_miss * hits - hit_time  over every run that
    shared the cache. This job's share is  avg_miss_end * new_hits - new_hit_time,  which
    in terms of the two snapshots is the expression below.
    """
    if first is last:
        return {"note": "single"}
    out = {k: last[k] - first[k] for k in COUNTS}
    if min(out.values()) < 0:
        return {"note": "reset"}
    out["reasons"] = {k: n for k, v in last["reasons"].items()
                      if (n := v - first["reasons"].get(k, 0)) > 0}
    first_hits = first["hits"] + first["remote_hits"]
    # FastCi clamps its estimate at 0, so 0 with hits means the hit time is unknown.
    if out["hits"] + out["remote_hits"] == 0:
        out["saved_s"] = 0.0
    elif last["estimated_saved_s"] <= 0 or (first_hits and first["estimated_saved_s"] <= 0):
        out["saved_s"] = None
    else:
        def avg_miss(s):
            return s["miss_compile_s"] / s["misses"] if s["misses"] else 0.0
        out["saved_s"] = (last["estimated_saved_s"] - first["estimated_saved_s"]
                          - first_hits * (avg_miss(last) - avg_miss(first)))
    return out


def parse_log(log):
    """FastCi data of one job: pipeline runs, compiler cache work and the time saved."""
    uses_fastci, pipelines, snapshots = False, [], {}
    for line in log.splitlines():
        if m := RUN_LINE.match(line):
            pipelines.append({
                "name": m[1], "ok": m[2] == "PASS",
                "wall_s": float(m[3]) / 1000, "saved_s": float(m[4]) / 1000,
                "executed": int(m[5]), "reused": int(m[6]),
                "failed": int(m[7]), "skipped": int(m[8])})
        elif m := STATS_LINE.match(line):
            if stats := parse_stats(m[1]):
                snapshots.setdefault(stats["cache_dir"], []).append(stats)
        elif ACTION_LINE.match(line):
            uses_fastci = True
    caches = [cache_delta(s[0], s[-1]) for s in snapshots.values()]
    saved = [x["saved_s"] for x in pipelines + caches if x.get("saved_s") is not None]
    return {"uses_fastci": uses_fastci or bool(pipelines or caches),
            "pipelines": pipelines, "caches": caches,
            "saved_s": sum(saved) if saved else None}


# ---- GitHub, through gh ----

class Failure(Exception):
    pass


def gh(*args, token=None):
    env = {k: v for k, v in os.environ.items()
           if k not in ("GH_TOKEN", "GITHUB_TOKEN", "GH_HOST", "GH_DEBUG")}
    env.update(GH_PROMPT_DISABLED="1", NO_COLOR="1")
    if token:
        env["GH_TOKEN"] = token  # this process only: the account active in the terminal stays as it is
    try:
        p = subprocess.run(["gh", *args], env=env, stdin=subprocess.DEVNULL, capture_output=True,
                           encoding="utf-8", errors="replace", timeout=90)
    except FileNotFoundError:
        raise Failure("GitHub CLI (gh) is not installed. Get it from https://cli.github.com.")
    except subprocess.TimeoutExpired:
        raise Failure("GitHub did not answer within 90 seconds.")
    if p.returncode:
        raise Failure(p.stderr.strip() or f"gh exited with code {p.returncode}")
    return p.stdout


def accounts():
    try:
        out = gh("auth", "status", "--json", "hosts")
    except Failure as e:
        if "unknown flag" in str(e):
            raise Failure("This GitHub CLI is too old. Update gh to 2.81 or later.")
        raise
    # shortcut: github.com only, pass GH_HOST and GH_ENTERPRISE_TOKEN when Enterprise is needed
    return [{"login": a["login"], "active": a["active"], "ok": a["state"] == "success"}
            for a in json.loads(out)["hosts"].get("github.com", [])]


def token_for(login):
    return gh("auth", "token", "--hostname", "github.com", "--user", login).strip()


def pages(path, token):
    return json.loads(gh("api", "--paginate", "--slurp", path, token=token))


def repos(login):
    return [{"name": r["full_name"], "private": r["private"]}
            for page in pages("user/repos?per_page=100&sort=pushed", token_for(login)) for r in page]


def run_info(r):
    return {"id": r["id"], "title": r["display_title"], "workflow": r["name"], "number": r["run_number"],
            "branch": r["head_branch"], "event": r["event"], "status": r["status"],
            "conclusion": r["conclusion"], "started": r["run_started_at"], "updated": r["updated_at"],
            "url": r["html_url"]}


def runs(login, repo, page):
    data = json.loads(gh("api", f"repos/{repo}/actions/runs?per_page=50&page={page}",
                         token=token_for(login)))
    return {"runs": [run_info(r) for r in data["workflow_runs"]], "more": page * 50 < data["total_count"]}


_parsed = {}  # (login, repo, job id) -> parse_log() result; logs of finished jobs never change


def job_data(login, repo, job, token):
    out = {"name": job["name"], "status": job["status"], "conclusion": job["conclusion"],
           "started": job["started_at"], "completed": job["completed_at"], "url": job["html_url"]}
    if job["status"] != "completed" or job["conclusion"] == "skipped":
        return out
    key = (login, repo, job["id"])
    if key not in _parsed:
        path = f"repos/{repo}/actions/jobs/{job['id']}/logs"
        try:
            try:
                log = gh("api", path, token=token)
            except Failure as e:  # gh refuses ANSI colours without this flag; older versions lack it
                if "--allow-escape-sequences" not in str(e):
                    raise
                log = gh("api", "--allow-escape-sequences", path, token=token)
        except Failure as e:
            return {**out, "error": "Log no longer available on GitHub."
                    if re.search(r"HTTP (404|410)", str(e)) else str(e)}
        _parsed[key] = parse_log(log)
    return {**out, **_parsed[key]}


def run_detail(login, repo, run_id):
    token = token_for(login)
    with ThreadPoolExecutor(8) as pool:
        run = pool.submit(gh, "api", f"repos/{repo}/actions/runs/{run_id}", token=token)
        jobs = [j for page in pages(f"repos/{repo}/actions/runs/{run_id}/jobs?per_page=100", token)
                for j in page["jobs"]]
        data = list(pool.map(lambda j: job_data(login, repo, j, token), jobs))
        return {"run": run_info(json.loads(run.result())), "jobs": data}


# ---- HTTP ----

PARAMS = {
    "account": re.compile(r"[A-Za-z0-9][\w-]*", re.A),
    "repo": re.compile(r"[A-Za-z0-9][\w-]*/(?!\.{1,2}$)[\w.-]+", re.A),
    "id": re.compile(r"\d{1,20}", re.A),
    "page": re.compile(r"[1-9]\d{0,3}", re.A),
}


def api(path, query):
    def arg(name):
        value = query.get(name, [""])[0]
        if not PARAMS[name].fullmatch(value):
            raise ValueError(f"invalid {name}")
        return value
    if path == "/api/accounts":
        return accounts()
    if path == "/api/repos":
        return repos(arg("account"))
    if path == "/api/runs":
        return runs(arg("account"), arg("repo"), int(arg("page")))
    if path == "/api/run":
        return run_detail(arg("account"), arg("repo"), arg("id"))
    raise LookupError


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        # The Host check stops DNS rebinding, the other two stop pages of other sites.
        hosts = [f"{h}:{self.server.server_port}" for h in ("127.0.0.1", "localhost")]
        host, origin = self.headers.get("Host"), self.headers.get("Origin")
        url = urlsplit(self.path)
        cross_site = self.headers.get("Sec-Fetch-Site", "none") not in ("none", "same-origin")
        if (host not in hosts or (origin and origin != f"http://{host}")
                or (cross_site and url.path != "/")):
            return self.reply(403, {"error": "Forbidden"})
        if url.path in STATIC:
            file, mime = STATIC[url.path]
            return self.reply(200, file.read_bytes(), mime)
        try:
            self.reply(200, api(url.path, parse_qs(url.query)))
        except LookupError:
            self.reply(404, {"error": "Not found"})
        except ValueError as e:
            self.reply(400, {"error": str(e)})
        except Failure as e:
            self.reply(502, {"error": str(e)})

    def reply(self, status, body, mime="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        for name, value in (("Content-Type", mime), ("Content-Length", str(len(data))),
                            ("Cache-Control", "no-store"), ("Content-Security-Policy", CSP),
                            ("X-Content-Type-Options", "nosniff"), ("Referrer-Policy", "no-referrer"),
                            ("Cross-Origin-Resource-Policy", "same-origin")):
            self.send_header(name, value)
        self.end_headers()
        try:
            self.wfile.write(data)
        except ConnectionError:
            pass  # the page moved on and dropped the request

    def log_message(self, *args):
        pass


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = os.name != "nt"  # on Windows it would let two servers share the port


def main():
    ap = argparse.ArgumentParser(description="Local dashboard for GitHub Actions runs that use FastCi.")
    ap.add_argument("--port", type=int, default=8787)
    port = ap.parse_args().port
    try:
        server = Server(("127.0.0.1", port), Handler)
    except OSError as e:
        sys.exit(f"Cannot listen on 127.0.0.1:{port}: {e.strerror}. Try --port with another number.")
    print(f"FastCi dashboard: http://127.0.0.1:{server.server_port}  (Ctrl+C to stop)", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
