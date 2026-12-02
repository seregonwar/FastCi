#!/usr/bin/env python3
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
"""Functional parity checks against scenarios from ccache and sccache.

The upstream projects ship large, implementation-specific test suites (ccache
counts its own storage entries; sccache talks to a JSON server). Depending on
those internals would test the adapter, not FastCi. This harness instead takes
the compile scenarios those suites exercise and checks the parts a cache must
never get wrong:

  * the cold compiler run is indistinguishable from a direct run (exit code,
    stdout, stderr, every declared artifact);
  * a second run after deleting the outputs is a cache hit and restores
    byte-identical artifacts;
  * invocations FastCi intentionally cannot model are uncacheable both times
    (never a false hit), and still match the direct compiler.

Scenarios are attributed in comments; keep them small and deterministic.
Run: python3 tests/upstream/parity.py --cc gcc --fastci build/fastci
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

FASTCI = None
CC = None
CXX = None
VERBOSE = False


def log(msg):
    if VERBOSE:
        sys.stderr.write(msg + "\n")


def run(cmd, cwd, env=None, timeout=180):
    proc = subprocess.run(
        cmd,
        cwd=cwd,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=timeout,
    )
    return proc


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def stats(cache):
    env = os.environ.copy()
    env["FASTCI_CACHE_DIR"] = cache
    proc = run([FASTCI, "cache", "stats", "--json"], cwd=cache, env=env)
    if proc.returncode != 0:
        raise RuntimeError(f"stats failed: {proc.stderr.decode(errors='replace')[-500:]}")
    return json.loads(proc.stdout.decode("utf-8"))


def zero(cache):
    env = os.environ.copy()
    env["FASTCI_CACHE_DIR"] = cache
    run([FASTCI, "cache", "zero"], cwd=cache, env=env)


def fci_env(cache):
    env = os.environ.copy()
    env["FASTCI_CACHE_DIR"] = cache
    for name in list(env):
        if name.startswith("CCACHE_") or name.startswith("SCCACHE_"):
            env.pop(name, None)
    return env


def make_project(root):
    write(
        os.path.join(root, "src", "common.h"),
        "#ifndef PARITY_COMMON_H\n#define PARITY_COMMON_H\n"
        "static inline int parity_mix(int x) { return x * 3 + 1; }\n#endif\n",
    )
    write(
        os.path.join(root, "src", "forced.h"),
        "#define PARITY_FORCED 41\n",
    )
    write(
        os.path.join(root, "src", "sys", "sys.h"),
        "#define PARITY_SYS 2\n",
    )
    write(
        os.path.join(root, "src", "quote", "quote.h"),
        "#define PARITY_QUOTE 3\n",
    )
    write(
        os.path.join(root, "src", "after", "after.h"),
        "#define PARITY_AFTER 4\n",
    )
    write(
        os.path.join(root, "src", "unit.c"),
        '#include "common.h"\n'
        "int parity_entry(void) { return parity_mix(7); }\n",
    )
    write(
        os.path.join(root, "src", "forced_user.c"),
        '#include "common.h"\n'
        "int parity_forced(void) { return PARITY_FORCED + parity_mix(1); }\n",
    )
    write(
        os.path.join(root, "src", "search.c"),
        '#include "common.h"\n'
        "#include <sys.h>\n"
        '#include "quote.h"\n'
        "#include <after.h>\n"
        "int parity_search(void) { return PARITY_SYS + PARITY_QUOTE + PARITY_AFTER; }\n",
    )
    write(
        os.path.join(root, "src", "warn.c"),
        "int parity_warn(void) { int unused = 1; return 0; }\n",
    )
    # Same translation unit behind an unknown extension; ccache's `-x c`
    # scenario must at least stay a correct, uncacheable invocation.
    write(
        os.path.join(root, "src", "unit.txt"),
        "int parity_x(void) { return 9; }\n",
    )
    write(
        os.path.join(root, "src", "def.c"),
        "#ifndef PARITY_DEF\n#error PARITY_DEF missing\n#endif\n"
        "int parity_def(void) { return PARITY_DEF; }\n",
    )
    write(
        os.path.join(root, "src", "wp.c"),
        "#ifndef PARITY_WP\n#error PARITY_WP missing\n#endif\n"
        "int parity_wp(void) { return PARITY_WP; }\n",
    )
    write(
        os.path.join(root, "src", "unit.cpp"),
        '#include <numeric>\n#include <vector>\n'
        '#include "common.h"\n'
        "int parity_cpp(int n) {\n"
        "    std::vector<int> values(static_cast<std::size_t>(n));\n"
        "    std::iota(values.begin(), values.end(), 0);\n"
        "    return std::accumulate(values.begin(), values.end(), 0) + parity_mix(2);\n"
        "}\n",
    )


# Each scenario runs the compiler directly, then FastCi cold and warm in the
# same cwd with the same relative paths. Artifact names are relative to cwd.
# cacheable=False means FastCi documents a conservative bail; the harness still
# requires correct outputs and no hit.
SCENARIOS = [
    {
        "name": "basic (ccache base)",
        "args": ["-O2", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "implicit -o (ccache base)",
        "args": ["-c", "../src/unit.c"],
        "outputs": ["unit.o"],
        "cacheable": True,
    },
    {
        "name": "warnings and pedantic (ccache base)",
        "args": ["-std=c11", "-O2", "-Wall", "-Wextra", "-pedantic",
                 "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "warnings as errors (ccache base)",
        "args": ["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "compile database fragment -MJ (ccache base)",
        "args": ["-MJ", "out.json", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o", "out.json"],
        "cacheable": True,
    },
    {
        "name": "lto object (ccache base)",
        "args": ["-flto", "-frandom-seed=parity", "-O2",
                 "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "forced include (ccache direct)",
        "args": ["-include", "../src/forced.h", "-c", "../src/forced_user.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "include search paths (ccache direct)",
        "args": ["-isystem", "../src/sys", "-iquote", "../src/quote",
                 "-idirafter", "../src/after", "-c", "../src/search.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "dependency file -MD (ccache depend)",
        "args": ["-MD", "-MF", "out.d", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o", "out.d"],
        "cacheable": True,
    },
    {
        "name": "dependency file -MMD (ccache depend)",
        "args": ["-MMD", "-MF", "out.d", "-MT", "out.o", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o", "out.d"],
        "cacheable": True,
    },
    {
        "name": "implicit depfile -MMD (ccache depend)",
        "args": ["-MMD", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o", "out.d"],
        "cacheable": True,
    },
    {
        "name": "position independent code (ccache base)",
        "args": ["-fPIC", "-O1", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "debug info (ccache base)",
        "args": ["-g", "-O0", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "color diagnostics replay (ccache color_diagnostics)",
        "args": ["-fdiagnostics-color=always", "-Wall", "-c", "../src/warn.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "json diagnostics replay (ccache serialize_diagnostics)",
        "args": ["-fdiagnostics-format=json", "-Wall", "-c", "../src/warn.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "macro prefix map (ccache debug_prefix_map)",
        "args": ["-fmacro-prefix-map=..=/parity-src", "-O1",
                 "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "preprocessor define passthrough (ccache base)",
        "args": ["-Wp,-DPARITY_WP=6", "-O1", "-c", "../src/wp.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "response file (ccache base)",
        "args": ["@args.rsp"],
        "outputs": ["out.o"],
        "cacheable": True,
        "rsp": "-O2 -c ../src/unit.c -o out.o\n",
    },
    {
        "name": "defines and pthread (ccache base)",
        "args": ["-DPARITY_DEF=5", "-pthread", "-O1", "-c", "../src/def.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "visibility (ccache base)",
        "args": ["-fvisibility=hidden", "-O1", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
    },
    {
        "name": "c++ template headers (ccache base)",
        "args": ["-std=c++17", "-O2", "-c", "../src/unit.cpp", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
        "cxx": True,
    },
    {
        "name": "c++ no exceptions/rtti (ccache base)",
        "args": ["-std=c++17", "-fno-exceptions", "-fno-rtti", "-O1",
                 "-c", "../src/unit.cpp", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": True,
        "cxx": True,
    },
    {
        "name": "language override -x c (ccache base)",
        "args": ["-x", "c", "-c", "../src/unit.txt", "-o", "out.o"],
        "outputs": ["out.o"],
        "cacheable": False,
    },
    {
        "name": "assembly output -S (ccache base)",
        "args": ["-S", "../src/unit.c", "-o", "out.s"],
        "outputs": ["out.s"],
        "cacheable": False,
    },
    {
        "name": "syntax only (ccache base)",
        "args": ["-fsyntax-only", "../src/unit.c"],
        "outputs": [],
        "cacheable": False,
    },
    {
        "name": "coverage side outputs (ccache base)",
        "args": ["--coverage", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": [],  # .gcno name is compiler-specific; correctness only
        "cacheable": False,
    },
    {
        "name": "keep temporary files (ccache base)",
        "args": ["-save-temps", "-c", "../src/unit.c", "-o", "out.o"],
        "outputs": [],
        "cacheable": False,
    },
]


def remove_outputs(cwd, outputs, extra=()):
    for name in list(outputs) + list(extra):
        path = os.path.join(cwd, name)
        if os.path.isdir(path):
            shutil.rmtree(path, ignore_errors=True)
        elif os.path.exists(path):
            os.unlink(path)


def snapshot(cwd, outputs):
    snap = {}
    for name in outputs:
        path = os.path.join(cwd, name)
        if os.path.exists(path):
            snap[name] = read_bytes(path)
    return snap


def main():
    global FASTCI, CC, CXX, VERBOSE
    ap = argparse.ArgumentParser()
    ap.add_argument("--fastci", required=True, help="fastci binary")
    ap.add_argument("--cc", default=os.environ.get("CC", "cc"))
    ap.add_argument("--cxx", default=os.environ.get("CXX", ""))
    ap.add_argument("--filter", default="")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    FASTCI = os.path.abspath(args.fastci)
    CC = args.cc
    CXX = args.cxx
    if not CXX:
        for suffix, repl in (("gcc", "g++"), ("clang", "clang++"), ("cc", "c++")):
            if os.path.basename(CC) == suffix:
                CXX = os.path.join(os.path.dirname(CC), repl) if os.path.dirname(CC) else repl
                break
    VERBOSE = args.verbose

    if not os.path.isfile(FASTCI):
        print(f"parity: fastci binary not found: {FASTCI}", file=sys.stderr)
        return 2
    probe = run([CC, "--version"], cwd=os.getcwd())
    if probe.returncode != 0:
        print(f"parity: compiler unavailable: {CC}", file=sys.stderr)
        return 2
    cxx_ok = False
    if CXX:
        cxx_ok = run([CXX, "--version"], cwd=os.getcwd()).returncode == 0

    passed = failed = skipped = 0
    root = tempfile.mkdtemp(prefix="fastci_parity_")
    try:
        make_project(root)
        for sc in SCENARIOS:
            if args.filter and args.filter not in sc["name"]:
                continue
            if sc.get("cxx") and not cxx_ok:
                skipped += 1
                log(f"SKIP {sc['name']}: C++ compiler unavailable")
                continue
            compiler = CXX if sc.get("cxx") else CC
            work = os.path.join(root, "work")
            shutil.rmtree(work, ignore_errors=True)
            os.makedirs(work)
            if "rsp" in sc:
                write(os.path.join(work, "args.rsp"), sc["rsp"])
            cache = os.path.join(root, "cache")
            shutil.rmtree(cache, ignore_errors=True)
            os.makedirs(cache)
            env = fci_env(cache)
            outputs = sc["outputs"]

            direct = run([compiler] + sc["args"], cwd=work)
            if direct.returncode != 0:
                skipped += 1
                log(f"SKIP {sc['name']}: direct compiler rejected the scenario: "
                    f"{direct.stderr.decode(errors='replace')[:300]}")
                continue
            ref = snapshot(work, outputs)
            remove_outputs(work, outputs, extra=("out.d", "out.s", "unit.o"))

            zero(cache)
            cold = run([FASTCI, "cc", compiler] + sc["args"], cwd=work, env=env)
            cold_stats = stats(cache)
            cold_out = snapshot(work, outputs)

            ok = True
            if cold.returncode != direct.returncode:
                ok = False
                print(f"FAIL {sc['name']}: cold exit {cold.returncode} != {direct.returncode}")
            if cold.stdout != direct.stdout:
                ok = False
                print(f"FAIL {sc['name']}: cold stdout differs")
            if cold.stderr != direct.stderr:
                ok = False
                print(f"FAIL {sc['name']}: cold stderr differs")
            if cold_out != ref:
                ok = False
                print(f"FAIL {sc['name']}: cold artifacts differ from direct compiler")

            if sc["cacheable"]:
                if cold_stats.get("misses", 0) != 1 or cold_stats.get("uncacheable", 0) != 0:
                    ok = False
                    print(f"FAIL {sc['name']}: cold stats {cold_stats} (expected 1 miss)")
                remove_outputs(work, outputs, extra=("out.d", "out.s", "unit.o"))
                warm = run([FASTCI, "cc", compiler] + sc["args"], cwd=work, env=env)
                warm_stats = stats(cache)
                warm_out = snapshot(work, outputs)
                if warm.returncode != direct.returncode:
                    ok = False
                    print(f"FAIL {sc['name']}: warm exit {warm.returncode} != {direct.returncode}")
                if warm.stdout != direct.stdout:
                    ok = False
                    print(f"FAIL {sc['name']}: warm stdout differs")
                if warm.stderr != direct.stderr:
                    ok = False
                    print(f"FAIL {sc['name']}: warm stderr differs")
                if warm_out != ref:
                    ok = False
                    print(f"FAIL {sc['name']}: restored artifacts differ")
                if warm_stats.get("hits", 0) != 1:
                    ok = False
                    print(f"FAIL {sc['name']}: warm stats {warm_stats} (expected 1 hit)")
            else:
                if cold_stats.get("hits", 0) != 0 or cold_stats.get("uncacheable", 0) != 1:
                    ok = False
                    print(f"FAIL {sc['name']}: cold stats {cold_stats} (expected uncacheable)")
                remove_outputs(work, outputs, extra=("out.d", "out.s", "unit.o"))
                again = run([FASTCI, "cc", compiler] + sc["args"], cwd=work, env=env)
                again_stats = stats(cache)
                again_out = snapshot(work, outputs)
                if again.returncode != direct.returncode:
                    ok = False
                    print(f"FAIL {sc['name']}: second exit {again.returncode} != {direct.returncode}")
                if again_out != ref:
                    ok = False
                    print(f"FAIL {sc['name']}: second artifacts differ")
                if again_stats.get("hits", 0) != 0:
                    ok = False
                    print(f"FAIL {sc['name']}: unexpected hit on uncacheable invocation")

            if ok:
                passed += 1
                print(f"PASS {sc['name']}")
            else:
                failed += 1
    finally:
        shutil.rmtree(root, ignore_errors=True)

    print(f"parity: {passed} passed, {failed} failed, {skipped} skipped")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
