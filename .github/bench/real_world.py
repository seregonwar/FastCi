#!/usr/bin/env python3
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only
"""Real-world C build benchmark suite: Linux kernel, SQLite, zstd, and curl.

Compares baseline (uncached gcc), ccache, sccache, and fastci on identical
source trees and identical build directories, verifying:
  - Cold build wall-clock time & cold overhead % vs baseline
  - Warm rebuild wall-clock time & speedup vs baseline
  - Bit-for-bit SHA-256 parity of EVERY generated .o object file AND final
    linked binary/archive against the uncached baseline (both cold and warm).

With --repeats N every tool is measured N times, in an order that rotates
from one run to the next, and the median is reported.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.request
import zipfile
from pathlib import Path
from typing import Any


PROJECTS: dict[str, dict[str, Any]] = {
    "sqlite": {
        "name": "SQLite 3.47.2",
        "url": "https://www.sqlite.org/2024/sqlite-amalgamation-3470200.zip",
        "archive": "sqlite-amalgamation-3470200.zip",
        "top_dir": "sqlite-amalgamation-3470200",
    },
    "zstd": {
        "name": "zstd 1.5.6",
        "url": "https://github.com/facebook/zstd/archive/refs/tags/v1.5.6.tar.gz",
        "archive": "zstd-1.5.6.tar.gz",
        "top_dir": "zstd-1.5.6",
    },
    "curl": {
        "name": "curl 8.11.1",
        "url": "https://github.com/curl/curl/releases/download/curl-8_11_1/curl-8.11.1.tar.xz",
        "archive": "curl-8.11.1.tar.xz",
        "top_dir": "curl-8.11.1",
    },
    "linux": {
        "name": "Linux kernel 6.12.6",
        "url": "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.12.6.tar.xz",
        "archive": "linux-6.12.6.tar.xz",
        "top_dir": "linux-6.12.6",
    },
}


def log(msg: str) -> None:
    print(f"[real-world-bench] {msg}", flush=True)


def run_cmd(
    cmd: list[str],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
    check: bool = True,
) -> subprocess.CompletedProcess[str]:
    res = subprocess.run(
        cmd,
        cwd=str(cwd) if cwd else None,
        env=env,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    if check and res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"--- stdout (tail) ---\n{res.stdout[-2000:]}\n"
            f"--- stderr (tail) ---\n{res.stderr[-2000:]}"
        )
    return res


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def snapshot_artifacts(build_dir: Path, final_binaries: list[str]) -> dict[str, Any]:
    """Hash every .o file under build_dir plus the final linked output(s)."""
    objs: dict[str, str] = {}
    for p in sorted(build_dir.rglob("*.o")):
        if p.is_file() and not p.is_symlink():
            rel = p.relative_to(build_dir).as_posix()
            # Skip Kbuild hostprogs / scripts helper objects if any
            if rel.startswith("scripts/") or "/scripts/" in rel:
                continue
            # Normalize zstd's CC-hashed build subdir (lib/obj/conf_<md5>/) so
            # identical .o files are compared 1:1 across baseline/fastci/ccache/sccache.
            rel = re.sub(r"(^|/)conf_[0-9a-f]+/", r"\1conf/", rel)
            objs[rel] = sha256_file(p)

    bins: dict[str, str] = {}
    for rel in final_binaries:
        fp = build_dir / rel
        if fp.is_file():
            bins[rel] = sha256_file(fp)
    return {"objects": objs, "binaries": bins}


def compare_parity(baseline: dict[str, Any], candidate: dict[str, Any]) -> dict[str, Any]:
    base_objs: dict[str, str] = baseline["objects"]
    cand_objs: dict[str, str] = candidate["objects"]
    matched = 0
    mismatched: list[str] = []
    missing: list[str] = []
    for rel, digest in base_objs.items():
        if rel not in cand_objs:
            missing.append(rel)
        elif cand_objs[rel] == digest:
            matched += 1
        else:
            mismatched.append(rel)

    base_bins: dict[str, str] = baseline["binaries"]
    cand_bins: dict[str, str] = candidate["binaries"]
    bin_matches: dict[str, bool] = {}
    for rel, digest in base_bins.items():
        bin_matches[rel] = (cand_bins.get(rel) == digest)

    all_objs_match = (len(base_objs) > 0 and matched == len(base_objs) and not mismatched and not missing)
    all_bins_match = (len(base_bins) > 0 and all(bin_matches.values()))
    return {
        "objects_matched": matched,
        "objects_total": len(base_objs),
        "objects_mismatched": mismatched[:10],
        "objects_missing": missing[:10],
        "binaries_match": bin_matches,
        "bit_for_bit_exact": bool(all_objs_match and all_bins_match),
    }


def download_and_extract(project_key: str, dl_dir: Path, src_root: Path) -> Path:
    info = PROJECTS[project_key]
    dl_dir.mkdir(parents=True, exist_ok=True)
    src_root.mkdir(parents=True, exist_ok=True)
    archive_path = dl_dir / info["archive"]
    extracted_dir = src_root / info["top_dir"]

    if not archive_path.is_file():
        log(f"Downloading {info['name']} from {info['url']} ...")
        tmp = archive_path.with_suffix(archive_path.suffix + ".part")
        urllib.request.urlretrieve(info["url"], tmp)
        tmp.replace(archive_path)

    if extracted_dir.is_dir():
        return extracted_dir

    log(f"Extracting {archive_path.name} ...")
    if archive_path.suffix == ".zip":
        with zipfile.ZipFile(archive_path, "r") as zf:
            zf.extractall(src_root)
    else:
        with tarfile.open(archive_path, "r:*") as tf:
            tf.extractall(src_root)
    if not extracted_dir.is_dir():
        raise RuntimeError(f"Expected extracted dir {extracted_dir} not found")
    return extracted_dir


def base_repro_env() -> dict[str, str]:
    env = os.environ.copy()
    env["LC_ALL"] = "C"
    env["TZ"] = "UTC"
    env["SOURCE_DATE_EPOCH"] = "0"
    env["KBUILD_BUILD_TIMESTAMP"] = "Thu Jan 1 00:00:00 UTC 1970"
    env["KBUILD_BUILD_USER"] = "fastci"
    env["KBUILD_BUILD_HOST"] = "bench"
    env["KBUILD_BUILD_VERSION"] = "1"
    for k in (
        "CCACHE_DIR",
        "SCCACHE_DIR",
        "FASTCI_CACHE_DIR",
        "FASTCI_REMOTE_URL",
        "FASTCI_DIST_URL",
        "CCACHE_DISABLE",
    ):
        env.pop(k, None)
    return env


def reset_dir(path: Path) -> None:
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True, exist_ok=True)


def tool_available(tool: str, fastci_bin: Path) -> bool:
    if tool == "baseline":
        return shutil.which("gcc") is not None
    if tool == "fastci":
        return fastci_bin.is_file()
    return shutil.which(tool) is not None


def prepare_tool_env(tool: str, cache_dir: Path, fastci_bin: Path) -> tuple[dict[str, str], list[str]]:
    env = base_repro_env()
    if tool == "baseline":
        return env, ["gcc"]
    if tool == "ccache":
        env["CCACHE_DIR"] = str(cache_dir)
        env["CCACHE_MAXSIZE"] = "5G"
        return env, [shutil.which("ccache") or "ccache", "gcc"]
    if tool == "sccache":
        env["SCCACHE_DIR"] = str(cache_dir)
        env["SCCACHE_CACHE_SIZE"] = "5G"
        env["SCCACHE_IDLE_TIMEOUT"] = "0"
        return env, [shutil.which("sccache") or "sccache", "gcc"]
    if tool == "fastci":
        env["FASTCI_CACHE_DIR"] = str(cache_dir)
        return env, [str(fastci_bin), "cc", "gcc"]
    raise ValueError(f"Unknown tool: {tool}")


def reset_sccache_daemon(env: dict[str, str]) -> None:
    sc = shutil.which("sccache")
    if sc:
        subprocess.run([sc, "--stop-server"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run([sc, "--start-server"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def collect_tool_stats(tool: str, env: dict[str, str], fastci_bin: Path) -> str:
    try:
        if tool == "ccache":
            return run_cmd(["ccache", "-s"], env=env, check=False).stdout.strip()
        if tool == "sccache":
            return run_cmd(["sccache", "--show-stats"], env=env, check=False).stdout.strip()
        if tool == "fastci":
            return run_cmd([str(fastci_bin), "stats"], env=env, check=False).stdout.strip()
    except Exception:
        pass
    return ""


# ---------------------------------------------------------------------------
# Per-project build drivers
# ---------------------------------------------------------------------------

def build_sqlite(
    src_dir: Path,
    build_dir: Path,
    cc_cmd: list[str],
    env: dict[str, str],
    jobs: int,
) -> tuple[float, list[str]]:
    reset_dir(build_dir)
    # Build sqlite3.o + shell.o in parallel and link sqlite3 (reproducible flags)
    cflags = [
        "-O2",
        "-DSQLITE_THREADSAFE=1",
        "-DSQLITE_ENABLE_FTS5",
        "-DSQLITE_ENABLE_JSON1",
        "-DSQLITE_ENABLE_RTREE",
        "-DSQLITE_OMIT_LOAD_EXTENSION",
        "-fno-ident",
        f"-I{src_dir}",
    ]
    t0 = time.perf_counter()
    p1 = subprocess.Popen(
        cc_cmd + cflags + ["-c", str(src_dir / "sqlite3.c"), "-o", str(build_dir / "sqlite3.o")],
        cwd=str(build_dir),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    p2 = subprocess.Popen(
        cc_cmd + cflags + ["-c", str(src_dir / "shell.c"), "-o", str(build_dir / "shell.o")],
        cwd=str(build_dir),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    out1, err1 = p1.communicate()
    out2, err2 = p2.communicate()
    if p1.returncode != 0 or p2.returncode != 0:
        raise RuntimeError(f"SQLite compile failed: rc=({p1.returncode},{p2.returncode})\n{err1}\n{err2}")
    run_cmd(
        ["gcc", str(build_dir / "sqlite3.o"), str(build_dir / "shell.o"), "-lpthread", "-lm", "-o", str(build_dir / "sqlite3")],
        cwd=build_dir,
        env=env,
    )
    elapsed = time.perf_counter() - t0
    return elapsed, ["sqlite3"]


def build_zstd(
    src_dir: Path,
    build_dir: Path,
    cc_cmd: list[str],
    env: dict[str, str],
    jobs: int,
) -> tuple[float, list[str]]:
    # Copy zstd tree into build_dir so Makefile compiles in-tree inside the
    # exact same path on every run (identical __FILE__ / debug paths).
    reset_dir(build_dir)
    shutil.copytree(src_dir, build_dir, dirs_exist_ok=True)
    cc_str = " ".join(cc_cmd)
    # Use deterministic ARFLAGS (D = zero timestamps/uid/gid in libzstd.a)
    cmd = [
        "make",
        f"-j{jobs}",
        f"CC={cc_str}",
        "ARFLAGS=rcD",
        "CFLAGS=-O3 -fno-ident",
        "libzstd.a",
        "-C",
        str(build_dir / "lib"),
    ]
    cmd_cli = [
        "make",
        f"-j{jobs}",
        f"CC={cc_str}",
        "CFLAGS=-O3 -fno-ident",
        "ZSTD_LEGACY_SUPPORT=0",
        "zstd-nomt",
        "-C",
        str(build_dir / "programs"),
    ]
    t0 = time.perf_counter()
    run_cmd(cmd, cwd=build_dir, env=env)
    run_cmd(cmd_cli, cwd=build_dir, env=env)
    elapsed = time.perf_counter() - t0
    return elapsed, ["lib/libzstd.a", "programs/zstd"]


def build_curl(
    src_dir: Path,
    build_dir: Path,
    cc_cmd: list[str],
    env: dict[str, str],
    jobs: int,
) -> tuple[float, list[str]]:
    reset_dir(build_dir)
    cmake_args = [
        "cmake",
        "-S",
        str(src_dir),
        "-B",
        str(build_dir),
        "-G",
        "Ninja",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_C_COMPILER=gcc",
        "-DCMAKE_C_FLAGS=-fno-ident",
        "-DBUILD_SHARED_LIBS=OFF",
        "-DCURL_USE_OPENSSL=ON",
        "-DCURL_USE_LIBPSL=OFF",
        "-DCURL_USE_LIBSSH2=OFF",
        "-DCURL_DISABLE_LDAP=ON",
        "-DCURL_DISABLE_LDAPS=ON",
        "-DHTTP_ONLY=OFF",
        "-DUSE_LIBIDN2=OFF",
        "-DUSE_NGHTTP2=OFF",
        "-DBUILD_TESTING=OFF",
        "-DBUILD_LIBCURL_DOCS=OFF",
        "-DBUILD_MISC_DOCS=OFF",
        "-DENABLE_CURL_MANUAL=OFF",
    ]
    if len(cc_cmd) > 1:
        # cc_cmd[:-1] is the compiler launcher (e.g. ["ccache"] or ["/path/fastci", "cc"])
        cmake_args.append("-DCMAKE_C_COMPILER_LAUNCHER=" + ";".join(cc_cmd[:-1]))
    # Configure outside timer so we measure compile+link (same config for all tools)
    run_cmd(cmake_args, cwd=build_dir, env=env)
    # Ensure deterministic archive timestamps
    t0 = time.perf_counter()
    run_cmd(["ninja", "-C", str(build_dir), f"-j{jobs}"], cwd=build_dir, env=env)
    elapsed = time.perf_counter() - t0
    return elapsed, ["src/curl"]


# Kernel configuration: "tiny" is tinyconfig plus the core subsystems listed in
# prepare_linux_config (about 870 objects); "defconfig" is the x86_64 defconfig
# (several thousand objects, a much longer run).
LINUX_CONFIG = "tiny"

LINUX_CONFIG_LABELS = {
    "tiny": "tinyconfig + core subsystems",
    "defconfig": "x86_64 defconfig",
}


def project_variant(project_key: str) -> str:
    return LINUX_CONFIG_LABELS[LINUX_CONFIG] if project_key == "linux" else ""


def prepare_linux_config(src_dir: Path, config_out: Path, env: dict[str, str]) -> None:
    """Generate a reproducible Linux kernel .config (see LINUX_CONFIG)."""
    if config_out.is_file():
        return
    tmp_build = config_out.parent / "_kcfg_tmp"
    reset_dir(tmp_build)
    base_target = "defconfig" if LINUX_CONFIG == "defconfig" else "tinyconfig"
    run_cmd(["make", f"O={tmp_build}", "ARCH=x86_64", base_target], cwd=src_dir, env=env)
    cfg_script = src_dir / "scripts" / "config"
    enable_opts = [
        "64BIT",
        "PRINTK",
        "TTY",
        "BINFMT_ELF",
        "PROC_FS",
        "SYSFS",
        "TMPFS",
        "SHMEM",
        "BLOCK",
        "NET",
        "INET",
        "UNIX",
        "MULTIUSER",
        "FUTEX",
        "EPOLL",
        "SIGNALFD",
        "TIMERFD",
        "EVENTFD",
        "SYSCTL",
        "BUG",
        "ELF_CORE",
        "SLUB",
        "SMP",
    ]
    cmd = [str(cfg_script), "--file", str(tmp_build / ".config")]
    if LINUX_CONFIG == "tiny":
        for opt in enable_opts:
            cmd.extend(["--enable", opt])
    # Ensure reproducible builds without random build-id/stack-validation host tool drift
    for opt in ("DEBUG_INFO", "DEBUG_INFO_BTF", "STACK_VALIDATION", "GCC_PLUGINS", "RANDOMIZE_BASE", "IKCONFIG"):
        cmd.extend(["--disable", opt])
    run_cmd(cmd, cwd=src_dir, env=env)
    run_cmd(["make", f"O={tmp_build}", "ARCH=x86_64", "olddefconfig"], cwd=src_dir, env=env)
    shutil.copy2(tmp_build / ".config", config_out)
    shutil.rmtree(tmp_build, ignore_errors=True)


def build_linux(
    src_dir: Path,
    build_dir: Path,
    cc_cmd: list[str],
    env: dict[str, str],
    jobs: int,
) -> tuple[float, list[str]]:
    cfg_cache = build_dir.parent / f"linux_repro_{LINUX_CONFIG}.config"
    prepare_linux_config(src_dir, cfg_cache, base_repro_env())

    reset_dir(build_dir)
    shutil.copy2(cfg_cache, build_dir / ".config")
    # Pre-run olddefconfig + prepare with plain gcc so every tool starts from
    # identical generated headers (autoconf.h, bounds.h, asm-offsets.h) and we
    # measure the real kernel compilation + vmlinux link.
    run_cmd(
        ["make", f"O={build_dir}", "ARCH=x86_64", "CC=gcc", "olddefconfig"],
        cwd=src_dir,
        env=env,
    )
    cc_str = " ".join(cc_cmd)
    t0 = time.perf_counter()
    run_cmd(
        [
            "make",
            f"O={build_dir}",
            "ARCH=x86_64",
            f"-j{jobs}",
            f"CC={cc_str}",
            "KCFLAGS=-fno-ident",
            "vmlinux",
        ],
        cwd=src_dir,
        env=env,
    )
    elapsed = time.perf_counter() - t0
    return elapsed, ["vmlinux"]


BUILDERS = {
    "sqlite": build_sqlite,
    "zstd": build_zstd,
    "curl": build_curl,
    "linux": build_linux,
}


def _median(values: list[float]) -> float:
    s = sorted(values)
    n = len(s)
    if n == 0:
        return 0.0
    mid = n // 2
    return s[mid] if n % 2 == 1 else (s[mid - 1] + s[mid]) / 2.0


def _parity_all(parities: list[dict[str, Any]]) -> dict[str, Any]:
    """Worst of several parity results: exact only if every run was exact."""
    worst = min(parities, key=lambda p: (p["bit_for_bit_exact"], p["objects_matched"]))
    out = dict(worst)
    out["runs"] = len(parities)
    out["runs_exact"] = sum(1 for p in parities if p["bit_for_bit_exact"])
    return out


def benchmark_project(
    project_key: str,
    fastci_bin: Path,
    work_dir: Path,
    dl_dir: Path,
    jobs: int,
    tools: list[str],
    repeats: int = 1,
) -> dict[str, Any]:
    """Runs every tool `repeats` times and reports the median.

    Each repetition builds the baseline once and, for each cache, a cold build
    from an empty cache followed by a warm build into a fresh build directory.
    The order of the tools rotates from one repetition to the next, so no tool
    always runs first (cold page cache) or last. Parity is checked on every run
    against the first baseline build.
    """
    info = PROJECTS[project_key]
    proj_dir = work_dir / project_key
    src_root = work_dir / "sources"
    build_dir = proj_dir / "build"
    caches_dir = proj_dir / "caches"
    proj_dir.mkdir(parents=True, exist_ok=True)
    caches_dir.mkdir(parents=True, exist_ok=True)

    src_dir = download_and_extract(project_key, dl_dir, src_root)
    builder = BUILDERS[project_key]

    result: dict[str, Any] = {
        "project": project_key,
        "name": info["name"],
        "variant": project_variant(project_key),
        "jobs": jobs,
        "repeats": repeats,
        "orders": [],
        "tools": {},
    }

    active: list[str] = []
    for tool in tools:
        if tool == "baseline" or tool_available(tool, fastci_bin):
            active.append(tool)
        else:
            log(f"[{project_key}] Skipping {tool} (not installed)")
            result["tools"][tool] = {"status": "unavailable"}

    base_snap: dict[str, Any] | None = None
    final_bins: list[str] = []
    runs: dict[str, dict[str, Any]] = {
        t: {"cold": [], "warm": [], "cold_par": [], "warm_par": [], "error": None, "stats": ""}
        for t in active
    }

    for rep in range(repeats):
        k = rep % len(active)
        order = active[k:] + active[:k]
        if base_snap is None and "baseline" in order:
            # The reference snapshot must exist before any cache is compared.
            order.remove("baseline")
            order.insert(0, "baseline")
        result["orders"].append(order)
        log(f"[{project_key}] run {rep + 1}/{repeats}, order: {', '.join(order)}")
        for tool in order:
            r = runs[tool]
            if r["error"] is not None:
                continue
            if tool == "baseline":
                log(f"[{project_key}] Running baseline (uncached gcc, -j{jobs}) ...")
                base_env, base_cc = prepare_tool_env("baseline", caches_dir / "baseline", fastci_bin)
                base_s, bins = builder(src_dir, build_dir, base_cc, base_env, jobs)
                snap = snapshot_artifacts(build_dir, bins)
                if base_snap is None:
                    base_snap = snap
                    final_bins = bins
                    log(
                        f"[{project_key}] baseline: {base_s:.2f}s | {len(snap['objects'])} .o files | "
                        f"binaries: {list(snap['binaries'].keys())}"
                    )
                else:
                    # The uncached build itself must be reproducible, or parity means nothing.
                    r["cold_par"].append(compare_parity(base_snap, snap))
                    log(f"[{project_key}] baseline: {base_s:.2f}s")
                r["cold"].append(base_s)
                continue

            assert base_snap is not None
            cdir = caches_dir / tool
            reset_dir(cdir)
            env, cc_cmd = prepare_tool_env(tool, cdir, fastci_bin)
            if tool == "sccache":
                reset_sccache_daemon(env)
            try:
                log(f"[{project_key}] Running {tool} COLD ...")
                cold_s, _ = builder(src_dir, build_dir, cc_cmd, env, jobs)
                cold_par = compare_parity(base_snap, snapshot_artifacts(build_dir, final_bins))
                log(f"[{project_key}] Running {tool} WARM ...")
                warm_s, _ = builder(src_dir, build_dir, cc_cmd, env, jobs)
                warm_par = compare_parity(base_snap, snapshot_artifacts(build_dir, final_bins))
                r["stats"] = collect_tool_stats(tool, env, fastci_bin)
                r["cold"].append(cold_s)
                r["warm"].append(warm_s)
                r["cold_par"].append(cold_par)
                r["warm_par"].append(warm_par)
                log(
                    f"[{project_key}] {tool}: cold={cold_s:.2f}s, warm={warm_s:.2f}s, "
                    f"parity cold={cold_par['objects_matched']}/{cold_par['objects_total']} "
                    f"(exact={cold_par['bit_for_bit_exact']}), "
                    f"warm={warm_par['objects_matched']}/{warm_par['objects_total']} "
                    f"(exact={warm_par['bit_for_bit_exact']})"
                )
            except Exception as exc:
                log(f"[{project_key}] {tool} FAILED: {exc}")
                r["error"] = str(exc)[-1200:]
            finally:
                if tool == "sccache":
                    sc = shutil.which("sccache")
                    if sc:
                        subprocess.run([sc, "--stop-server"], env=env,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    assert base_snap is not None
    base_runs = runs["baseline"]["cold"]
    base_s = _median(base_runs)
    result["tu_count"] = len(base_snap["objects"])
    result["binaries"] = list(base_snap["binaries"].keys())
    result["baseline_s"] = round(base_s, 3)
    base_entry: dict[str, Any] = {
        "status": "ok",
        "cold_s": round(base_s, 3),
        "warm_s": round(base_s, 3),
        "cold_runs": [round(x, 3) for x in base_runs],
        "cold_overhead_pct": 0.0,
        "warm_speedup": 1.0,
        "tu_count": result["tu_count"],
    }
    if runs["baseline"]["cold_par"]:
        base_entry["reproducible"] = _parity_all(runs["baseline"]["cold_par"])
    result["tools"]["baseline"] = base_entry

    for tool in active:
        if tool == "baseline":
            continue
        r = runs[tool]
        if r["error"] is not None or not r["cold"]:
            result["tools"][tool] = {"status": "error", "error": r["error"] or "no run"}
            continue
        cold_s = _median(r["cold"])
        warm_s = _median(r["warm"])
        cold_overhead_pct = ((cold_s - base_s) / base_s) * 100.0 if base_s > 0 else 0.0
        warm_speedup = (base_s / warm_s) if warm_s > 0 else 0.0
        result["tools"][tool] = {
            "status": "ok",
            "cold_s": round(cold_s, 3),
            "warm_s": round(warm_s, 3),
            "cold_runs": [round(x, 3) for x in r["cold"]],
            "warm_runs": [round(x, 3) for x in r["warm"]],
            "cold_overhead_pct": round(cold_overhead_pct, 2),
            "warm_speedup": round(warm_speedup, 2),
            "cold_parity": _parity_all(r["cold_par"]),
            "warm_parity": _parity_all(r["warm_par"]),
            "stats": r["stats"],
        }
        log(
            f"[{project_key}] {tool}: median of {len(r['cold'])}: cold={cold_s:.2f}s "
            f"({cold_overhead_pct:+.1f}%), warm={warm_s:.2f}s ({warm_speedup:.1f}x)"
        )

    return result


def render_markdown(report: dict[str, Any]) -> str:
    lines: list[str] = []
    lines.append("## Real-World Build Benchmarks & Bit-for-Bit Output Parity")
    lines.append("")
    lines.append(
        f"Host: `{report['host']['os']} {report['host']['arch']}` | "
        f"CPUs: `{report['host']['cpus']}` | GCC: `{report['host']['gcc']}` | "
        f"ccache: `{report['host']['ccache']}` | sccache: `{report['host']['sccache']}`"
    )
    lines.append("")
    reps = sorted({int(p.get("repeats", 1)) for p in report["projects"]})
    if reps and reps != [1]:
        lines.append(
            f"Times are the median of {'/'.join(str(x) for x in reps)} runs per tool; the order of the "
            "tools rotates from one run to the next. Parity must hold on every run."
        )
        lines.append("")
    lines.append(
        "| Project | TUs (`.o`) | Tool | Cold (s) | Cold vs Baseline | Warm (s) | Warm Speedup | Bit-for-Bit Parity (Cold / Warm) |"
    )
    lines.append("|---|---:|---|---:|---:|---:|---:|---|")
    for proj in report["projects"]:
        tu = proj.get("tu_count", 0)
        pname = proj["name"] + (f" ({proj['variant']})" if proj.get("variant") else "")
        for tool_name in ("baseline", "fastci", "ccache", "sccache"):
            tdata = proj["tools"].get(tool_name)
            if not tdata:
                continue
            status = tdata.get("status")
            if status != "ok":
                lines.append(f"| {pname} | {tu} | `{tool_name}` | — | — | — | — | `{status}` |")
                continue
            if tool_name == "baseline":
                lines.append(
                    f"| **{pname}** | {tu} | `baseline (gcc)` | {tdata['cold_s']:.2f}s | ref | — | 1.0x | reference SHA-256 |"
                )
            else:
                cp = tdata["cold_parity"]
                wp = tdata["warm_parity"]
                c_tag = "EXACT" if cp["bit_for_bit_exact"] else f"{cp['objects_matched']}/{cp['objects_total']}"
                w_tag = "EXACT" if wp["bit_for_bit_exact"] else f"{wp['objects_matched']}/{wp['objects_total']}"
                bold = "**" if tool_name == "fastci" else ""
                lines.append(
                    f"| {pname} | {tu} | {bold}`{tool_name}`{bold} | "
                    f"{bold}{tdata['cold_s']:.2f}s{bold} | {tdata['cold_overhead_pct']:+.1f}% | "
                    f"{bold}{tdata['warm_s']:.2f}s{bold} | {bold}{tdata['warm_speedup']:.1f}x{bold} | "
                    f"{c_tag} / {w_tag} |"
                )
    lines.append("")
    return "\n".join(lines)


def tool_version_line(cmd: list[str]) -> str:
    try:
        out = run_cmd(cmd, check=False).stdout.strip().splitlines()
        return out[0] if out else "unknown"
    except Exception:
        return "unavailable"


def main() -> int:
    ap = argparse.ArgumentParser(description="FastCi real-world C build benchmark suite")
    ap.add_argument("--project", choices=["all", "sqlite", "zstd", "curl", "linux"], default="all")
    ap.add_argument("--fastci", required=True, help="Path to built fastci binary")
    ap.add_argument("--work", default="/tmp/fastci-real-world-bench", help="Working directory")
    ap.add_argument("--downloads", default="/tmp/fastci-real-world-dl", help="Source tarball cache directory")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--out", required=True, help="Output JSON report path")
    ap.add_argument("--markdown-out", default="", help="Optional Markdown summary output path")
    ap.add_argument("--merge", nargs="*", help="Merge multiple per-project JSON reports into --out")
    ap.add_argument("--repeats", type=int, default=1,
                    help="Runs per tool; the median is reported and the tool order rotates")
    ap.add_argument("--linux-config", choices=sorted(LINUX_CONFIG_LABELS), default="tiny",
                    help="Kernel configuration for the linux project")
    args = ap.parse_args()
    if args.repeats < 1:
        ap.error("--repeats must be at least 1")
    global LINUX_CONFIG
    LINUX_CONFIG = args.linux_config

    if args.merge:
        merged_projects: list[dict[str, Any]] = []
        host_meta: dict[str, Any] = {}
        for path_str in args.merge:
            data = json.loads(Path(path_str).read_text(encoding="utf-8"))
            if not host_meta:
                host_meta = data.get("host", {})
            merged_projects.extend(data.get("projects", []))
        order = {"sqlite": 0, "zstd": 1, "curl": 2, "linux": 3}
        merged_projects.sort(key=lambda p: order.get(p.get("project", ""), 99))
        report = {"host": host_meta, "projects": merged_projects}
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        md = render_markdown(report)
        print(md)
        if args.markdown_out:
            Path(args.markdown_out).write_text(md + "\n", encoding="utf-8")
        return 0

    fastci_bin = Path(args.fastci).resolve()
    work_dir = Path(args.work).resolve()
    dl_dir = Path(args.downloads).resolve()
    projects = ["sqlite", "zstd", "curl", "linux"] if args.project == "all" else [args.project]
    tools = ["baseline", "fastci", "ccache", "sccache"]

    host_meta = {
        "os": platform.system(),
        "arch": platform.machine(),
        "cpus": os.cpu_count() or 1,
        "gcc": tool_version_line(["gcc", "--version"]),
        "ccache": tool_version_line(["ccache", "--version"]),
        "sccache": tool_version_line(["sccache", "--version"]),
        "fastci": tool_version_line([str(fastci_bin), "version"]),
    }

    results: list[dict[str, Any]] = []
    parity_failed = False
    for p in projects:
        res = benchmark_project(p, fastci_bin, work_dir, dl_dir, args.jobs, tools, args.repeats)
        results.append(res)
        fci = res["tools"].get("fastci", {})
        if fci.get("status") != "ok":
            parity_failed = True
        else:
            if not fci["cold_parity"]["bit_for_bit_exact"] or not fci["warm_parity"]["bit_for_bit_exact"]:
                log(f"ERROR: FastCi bit-for-bit parity mismatch on {p}!")
                parity_failed = True

    report = {"host": host_meta, "projects": results}
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    md = render_markdown(report)
    print(md)
    if args.markdown_out:
        Path(args.markdown_out).write_text(md + "\n", encoding="utf-8")

    return 1 if parity_failed else 0


if __name__ == "__main__":
    sys.exit(main())
