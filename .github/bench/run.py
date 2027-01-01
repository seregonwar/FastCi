#!/usr/bin/env python3
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only
"""Cross-platform benchmark harness for .github/workflows/bench.yml (Python 3.8+, stdlib only).

Runs:
  1. `fastci bench --iters N --json` (ASM vs C kernels, sJson, slibz, dep_scan, statcache, CAS).
  2. Real-world 12-job multi-stage DAG pipeline (cold vs warm CAS + statcache + direct-spawn),
     best of 3 repeats, capturing wall time, billed runner-weighted time, peak RSS, statcache
     hit/miss ratio, and direct-spawn count.
  3. Multi-language `fastci deps` scan on FastCi's own C sources.

Writes a single platform JSON file ready to merge across the CI matrix.
"""
import argparse
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time


def run_cmd(cmd, cwd=None, check=True):
    t0 = time.perf_counter()
    proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    dt_ms = (time.perf_counter() - t0) * 1000.0
    if check and proc.returncode != 0:
        sys.stderr.write(f"Command failed ({proc.returncode}): {' '.join(cmd)}\n")
        sys.stderr.write(proc.stdout + "\n" + proc.stderr + "\n")
        raise RuntimeError(f"command failed: {cmd[0]}")
    return proc.stdout, proc.stderr, dt_ms, proc.returncode


def detect_cpu_model():
    sysname = platform.system().lower()
    try:
        if sysname == "linux" and os.path.exists("/proc/cpuinfo"):
            with open("/proc/cpuinfo", "r", encoding="utf-8", errors="ignore") as f:
                for line in f:
                    if line.lower().startswith(("model name", "hardware", "model\t")):
                        parts = line.split(":", 1)
                        if len(parts) == 2 and parts[1].strip():
                            return parts[1].strip()
        elif sysname == "darwin":
            out, _, _, rc = run_cmd(["sysctl", "-n", "machdep.cpu.brand_string"], check=False)
            if rc == 0 and out.strip():
                return out.strip()
        elif sysname == "windows":
            out, _, _, rc = run_cmd(
                ["powershell", "-NoProfile", "-Command",
                 "(Get-CimInstance Win32_Processor | Select-Object -First 1 -ExpandProperty Name)"],
                check=False,
            )
            if rc == 0 and out.strip():
                return out.strip()
    except Exception:
        pass
    return platform.processor() or platform.machine() or "unknown"


def git_meta(repo_dir):
    meta = {"commit": os.environ.get("GITHUB_SHA", ""), "subject": "", "branch": ""}
    try:
        if not meta["commit"]:
            out, _, _, rc = run_cmd(["git", "rev-parse", "HEAD"], cwd=repo_dir, check=False)
            if rc == 0:
                meta["commit"] = out.strip()
        out, _, _, rc = run_cmd(["git", "log", "-1", "--format=%s"], cwd=repo_dir, check=False)
        if rc == 0:
            meta["subject"] = out.strip()
        out, _, _, rc = run_cmd(["git", "rev-parse", "--abbrev-ref", "HEAD"], cwd=repo_dir, check=False)
        if rc == 0:
            meta["branch"] = out.strip()
    except Exception:
        pass
    return meta


def create_pipeline_fixture(work_dir, fastci_bin):
    """Build a realistic 12-job multi-stage DAG using fastci pack (zero shell deps)."""
    src_dir = os.path.join(work_dir, "src")
    out_dir = os.path.join(work_dir, "out")
    os.makedirs(src_dir, exist_ok=True)
    os.makedirs(out_dir, exist_ok=True)

    for i in range(24):
        p = os.path.join(src_dir, f"mod_{i:02d}.c")
        with open(p, "w", encoding="utf-8") as f:
            f.write(f"/* module {i} */\n")
            f.write("static const unsigned char data[] = {\n")
            for r in range(64):
                f.write(f"  {(i + r) & 255}, {(i * 3 + r) & 255}, {(i * 7 + r) & 255}, {(r * 11) & 255},\n")
            f.write("};\n")

    jobs = []
    for i in range(8):
        in_files = [f"src/mod_{i * 3 + k:02d}.c" for k in range(3)]
        out_file = f"out/shard_{i}.slz"
        jobs.append({
            "id": f"shard-{i}",
            "cmd": [fastci_bin, "pack", out_file] + in_files + ["--codec", "lz4"],
            "inputs": in_files,
            "outputs": [out_file],
        })

    for g in range(3):
        lo = g * 3
        hi = min(8, lo + 3)
        deps = [f"shard-{k}" for k in range(lo, hi)]
        ins = [f"out/shard_{k}.slz" for k in range(lo, hi)]
        out_file = f"out/group_{g}.slz"
        jobs.append({
            "id": f"group-{g}",
            "needs": deps,
            "cmd": [fastci_bin, "pack", out_file] + ins + ["--codec", "lz4"],
            "inputs": ins,
            "outputs": [out_file],
        })

    jobs.append({
        "id": "bundle-final",
        "needs": ["group-0", "group-1", "group-2"],
        "cmd": [fastci_bin, "pack", "out/bundle.slz",
                "out/group_0.slz", "out/group_1.slz", "out/group_2.slz",
                "--codec", "lz4"],
        "inputs": ["out/group_0.slz", "out/group_1.slz", "out/group_2.slz"],
        "outputs": ["out/bundle.slz"],
    })

    manifest = {
        "version": "1",
        "name": "bench-dag-12",
        "cache_dir": ".fastci-bench-cache",
        "jobs": jobs,
    }
    mpath = os.path.join(work_dir, "fastci.json")
    with open(mpath, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
    return mpath


def bench_pipeline(fastci_bin, repeats=3):
    best_cold = None
    best_warm = None

    for _ in range(repeats):
        work_dir = tempfile.mkdtemp(prefix="fci_pipe_bench_")
        try:
            mpath = create_pipeline_fixture(work_dir, fastci_bin)
            rep_cold = os.path.join(work_dir, "rep_cold.json")
            rep_warm = os.path.join(work_dir, "rep_warm.json")

            _, _, cold_proc_ms, _ = run_cmd(
                [fastci_bin, "run", "-f", mpath, "--report", rep_cold], cwd=work_dir
            )
            with open(rep_cold, "r", encoding="utf-8") as f:
                c = json.load(f)
            c["proc_wall_ms"] = cold_proc_ms

            shutil.rmtree(os.path.join(work_dir, "out"), ignore_errors=True)
            os.makedirs(os.path.join(work_dir, "out"), exist_ok=True)
            _, _, warm_proc_ms, _ = run_cmd(
                [fastci_bin, "run", "-f", mpath, "--report", rep_warm], cwd=work_dir
            )
            with open(rep_warm, "r", encoding="utf-8") as f:
                w = json.load(f)
            w["proc_wall_ms"] = warm_proc_ms

            if best_cold is None or c["wall_ms"] < best_cold["wall_ms"]:
                best_cold = c
            if best_warm is None or w["wall_ms"] < best_warm["wall_ms"]:
                best_warm = w
        finally:
            shutil.rmtree(work_dir, ignore_errors=True)

    return {
        "jobs": 12,
        "cold_wall_ms": round(best_cold["wall_ms"], 3),
        "warm_wall_ms": round(best_warm["wall_ms"], 3),
        "cold_proc_ms": round(best_cold["proc_wall_ms"], 3),
        "warm_proc_ms": round(best_warm["proc_wall_ms"], 3),
        "speedup": round(best_cold["wall_ms"] / max(best_warm["wall_ms"], 0.001), 2),
        "runner_cost_multiplier": best_warm.get("runner_cost_multiplier", 1.0),
        "cold_billed_ms": round(best_cold.get("billed_wall_ms", best_cold["wall_ms"]), 3),
        "warm_billed_ms": round(best_warm.get("billed_wall_ms", best_warm["wall_ms"]), 3),
        "warm_cached_jobs": best_warm.get("jobs_cached", 0),
        "warm_statcache_hits": best_warm.get("statcache_hits", 0),
        "warm_statcache_misses": best_warm.get("statcache_misses", 0),
        "cold_rss_kb": best_cold.get("self_peak_rss_kb", 0),
        "warm_rss_kb": best_warm.get("self_peak_rss_kb", 0),
    }


def bench_repo_deps(fastci_bin, repo_dir):
    entry = os.path.join("src", "main.c")
    if not os.path.exists(os.path.join(repo_dir, entry)):
        return None
    best_ms = None
    info = None
    for _ in range(3):
        out, _, dt_ms, rc = run_cmd(
            [fastci_bin, "deps", "--lang", "c", "-I", "include", "-I", "third_party/sJson/include",
             "-I", "third_party/slibz/include", "--json", entry],
            cwd=repo_dir,
            check=False,
        )
        if rc != 0:
            return None
        parsed = json.loads(out)
        if best_ms is None or dt_ms < best_ms:
            best_ms = dt_ms
            info = parsed
    return {
        "wall_ms": round(best_ms, 3),
        "files_scanned": info.get("files_scanned", 0),
        "bytes_scanned": info.get("bytes_scanned", 0),
    }


def main():
    ap = argparse.ArgumentParser(description="Run FastCi platform benchmark")
    ap.add_argument("--bin", required=True, help="Path to fastci binary")
    ap.add_argument("--target", required=True, help="Logical target id (e.g. linux-x86_64-filc)")
    ap.add_argument("--label", required=True, help="Human-readable label for charts")
    ap.add_argument("--toolchain", default="", help="Compiler/runtime description")
    ap.add_argument("--iters", type=int, default=12, help="Iterations for fastci bench")
    ap.add_argument("--repeats", type=int, default=3, help="Pipeline benchmark repeats (best-of-N)")
    ap.add_argument("--real-builds", action="store_true",
                    help="Also run real-world CMake+Ninja, Cargo, and Gradle comparative benchmarks")
    ap.add_argument("--real-cc", default=None,
                    help="Explicit C compiler for CMake+Ninja real-world benchmark")
    ap.add_argument("--out", required=True, help="Output JSON file path")
    args = ap.parse_args()

    fastci_bin = os.path.abspath(args.bin)
    repo_dir = os.getcwd()

    best_micro = None
    for _ in range(2):
        out, _, _, _ = run_cmd([fastci_bin, "bench", "--iters", str(args.iters), "--json"])
        m = json.loads(out)
        if best_micro is None or m.get("crc32c_hw_mbps", 0) > best_micro.get("crc32c_hw_mbps", 0):
            best_micro = m

    pipe = bench_pipeline(fastci_bin, repeats=args.repeats)
    repo_deps = bench_repo_deps(fastci_bin, repo_dir)
    real_builds = None
    if args.real_builds:
        here = os.path.dirname(os.path.abspath(__file__))
        if here not in sys.path:
            sys.path.insert(0, here)
        import real_builds as rb_mod
        # FastCi caches supported GCC/Clang/Fil-C link steps (ccache/sccache are
        # compiler-only). Exercise that on every Unix target; Windows MSVC links
        # go through CMake's vs_link_exe with /MANIFEST:EMBED, which stays direct.
        linker = fastci_bin if args.target != "windows-x64-msvc" else None
        real_builds = rb_mod.run_all_real_builds(
            fastci_bin, c_compiler=args.real_cc, linker_launcher=linker
        )
    gmeta = git_meta(repo_dir)

    result = {
        "schema_version": 2,
        "target": args.target,
        "label": args.label,
        "toolchain": args.toolchain,
        "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "commit": gmeta["commit"],
        "subject": gmeta["subject"],
        "branch": gmeta["branch"],
        "run_url": (
            f"{os.environ.get('GITHUB_SERVER_URL', 'https://github.com')}/"
            f"{os.environ.get('GITHUB_REPOSITORY', 'seregonwar/FastCi')}/actions/runs/"
            f"{os.environ.get('GITHUB_RUN_ID', '')}"
            if os.environ.get("GITHUB_RUN_ID")
            else ""
        ),
        "system": {
            "os": platform.system(),
            "release": platform.release(),
            "arch": platform.machine(),
            "cpus": os.cpu_count() or 1,
            "cpu_model": detect_cpu_model(),
            "runner_os": os.environ.get("RUNNER_OS", platform.system()),
            "runner_arch": os.environ.get("RUNNER_ARCH", platform.machine()),
        },
        "micro": best_micro,
        "pipeline": pipe,
        "repo_deps": repo_deps,
        "real_builds": real_builds,
    }

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(result, f, indent=2)
    print(
        f"[{args.target}] CRC32C={best_micro.get('crc32c_hw_mbps', 0):.0f} MB/s "
        f"find_byte={best_micro.get('find_byte_asm_mbps', 0):.0f} MB/s "
        f"DAG cold={pipe['cold_wall_ms']:.1f}ms -> warm={pipe['warm_wall_ms']:.1f}ms "
        f"({pipe['speedup']:.1f}x) RSS={pipe['warm_rss_kb']}KiB"
    )
    if real_builds:
        parts = []
        for k in ("cmake_ninja", "cargo", "gradle"):
            w = real_builds.get(k) or {}
            st = w.get("status", "missing")
            if st == "ok":
                fc = w.get("fastci") or {}
                rest = fc.get("cache_restored_ms", 0)
                dag = fc.get("dag_proc_ms", fc.get("cache_restored_proc_ms", 0))
                parts.append(f"{k}=ok(rest={rest:.1f}ms,dag={dag:.1f}ms)")
            else:
                parts.append(f"{k}={st}({w.get('reason', '')})")
        print(f"[{args.target}] real_builds: " + " | ".join(parts))


if __name__ == "__main__":
    main()
