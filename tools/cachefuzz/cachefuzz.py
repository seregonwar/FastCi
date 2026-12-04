#!/usr/bin/env python3
"""cachefuzz: differential correctness harness for compiler caches.

Generates random, seed-reproducible C include trees, mutates them between builds
and compiles every step once without a cache (the reference) and once through each
cache under test (FastCi `fastci wrap --`, ccache, sccache). An object returned by a
cache *hit* that differs byte-for-byte from the reference object is a WRONG HIT: the
cache served a stale or foreign result. Hits, misses and uncacheable calls are counted
too, so the harness also measures how often each cache reuses work it could reuse.

Usage (see tools/cachefuzz/README.md):
    python tools/cachefuzz/cachefuzz.py --scenarios 50 --steps 8 --seed 1
    python tools/cachefuzz/cachefuzz.py --compilers msvc --scenario-seed 123456 --keep -v

Only the Python 3.8+ standard library is used.
"""
from __future__ import annotations

import argparse
import concurrent.futures as cf
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

IS_WIN = os.name == "nt"
HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent

INC_DIRS = ["inc1", "inc2", "inc3"]
NAME_POOL = ["a.h", "b.h", "c.h", "cfg.h", "util.h", "defs.h", "n.h", "core.h"]
SUB_POOL = ["sub", "lib", "detail"]


# --------------------------------------------------------------------------------------
# Toolchains
# --------------------------------------------------------------------------------------

@dataclass
class Compiler:
    name: str                 # msvc | clang-cl | clang | gcc
    exe: str                  # absolute path
    env: Dict[str, str]
    msvc_style: bool          # cl-style command line
    features: Dict[str, bool] = field(default_factory=dict)
    std_flags: List[str] = field(default_factory=list)

    def obj_name(self) -> str:
        return "main.obj" if self.msvc_style else "main.o"

    def command(self, defines: List[str], src: str = "main.c") -> List[str]:
        out = os.path.join("out", self.obj_name())
        if self.msvc_style:
            cmd = [self.exe, "/nologo", "/c", "/Brepro"] + self.std_flags
            cmd += ["/I" + d for d in INC_DIRS]
            cmd += ["/D" + d for d in defines]
            cmd += ["/Fo" + out, src]
        else:
            cmd = [self.exe, "-c"] + self.std_flags
            cmd += ["-I" + d for d in INC_DIRS]
            cmd += ["-D" + d for d in defines]
            cmd += ["-o", out, src]
        return cmd


def _msvc_env() -> Optional[Dict[str, str]]:
    """Environment of a VS Developer prompt (x64), or the current one if cl is on PATH."""
    if shutil.which("cl"):
        return dict(os.environ)
    if not IS_WIN:
        return None
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / \
        "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if not vswhere.exists():
        return None
    try:
        inst = subprocess.run([str(vswhere), "-latest", "-products", "*", "-requires",
                               "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                               "-property", "installationPath"],
                              capture_output=True, text=True, timeout=60).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return None
    vcvars = Path(inst) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
    if not inst or not vcvars.exists():
        return None
    r = subprocess.run(f'cmd /s /c ""{vcvars}" >nul 2>&1 && set"', capture_output=True,
                       text=True, shell=True, timeout=120)
    env = {}
    for line in r.stdout.splitlines():
        k, sep, v = line.partition("=")
        if sep and k:
            env[k] = v
    return env if env.get("PATH") else None


def _which(name: str, env: Dict[str, str], extra: List[str] = ()) -> Optional[str]:
    p = shutil.which(name, path=env.get("PATH") or env.get("Path"))
    if p:
        return os.path.abspath(p)
    for d in extra:
        cand = Path(d) / (name + (".exe" if IS_WIN else ""))
        if cand.exists():
            return str(cand)
    return None


def find_compilers(wanted: List[str], gcc_path: Optional[str]) -> Tuple[List[Compiler], List[str]]:
    found: List[Compiler] = []
    skipped: List[str] = []
    base_env = dict(os.environ)
    msvc_env = None
    for name in wanted:
        if name == "msvc":
            msvc_env = msvc_env or _msvc_env()
            exe = _which("cl", msvc_env) if msvc_env else None
            if not exe:
                skipped.append("msvc: cl.exe not found (no VS Build Tools / vcvars64)")
                continue
            found.append(Compiler("msvc", exe, msvc_env, True))
        elif name == "clang-cl":
            exe = _which("clang-cl", base_env, [r"C:\Program Files\LLVM\bin"] if IS_WIN else [])
            if not exe:
                skipped.append("clang-cl: not found on PATH")
                continue
            found.append(Compiler("clang-cl", exe, base_env, True))
        elif name == "clang":
            exe = _which("clang", base_env, [r"C:\Program Files\LLVM\bin"] if IS_WIN else [])
            if not exe:
                skipped.append("clang: not found on PATH")
                continue
            found.append(Compiler("clang", exe, base_env, False))
        elif name == "gcc":
            extra = [r"C:\msys64\ucrt64\bin", r"C:\msys64\mingw64\bin"] if IS_WIN else []
            exe = gcc_path or _which("gcc", base_env, extra)
            if not exe:
                skipped.append("gcc: not found on PATH (or pass --gcc)")
                continue
            env = dict(base_env)
            # MinGW gcc needs its own bin dir on PATH for cc1/as DLLs.
            env["PATH"] = str(Path(exe).parent) + os.pathsep + env.get("PATH", "")
            found.append(Compiler("gcc", exe, env, False))
        else:
            skipped.append(f"{name}: unknown compiler name")
    return found, skipped


PROBES = {
    # feature: (source, needs_file)
    "has_include": '#if __has_include("p.h")\n#include "p.h"\n#endif\nint x = PV;\n',
    "include_next": '#include <p.h>\nint x = PV;\n',
    "embed": 'const unsigned char e[] = {\n#embed "d.bin"\n};\n',
    "includer_search": '#include "s/q.h"\nint x = PV;\n',
}


def probe_features(cc: Compiler, root: Path) -> None:
    """Find which preprocessor features this compiler accepts; also check determinism."""
    std_candidates = [[]]
    if cc.msvc_style:
        std_candidates = [["/std:clatest"], ["/std:c17"], ["/clang:-std=c23"], []]
    else:
        std_candidates = [["-std=c23"], ["-std=c2x"], []]
        if cc.name == "clang" and IS_WIN:
            # The MSVC-target clang driver stamps the COFF header with the time unless told not to.
            std_candidates = [["-mno-incremental-linker-compatible"] + f for f in std_candidates]
    for flags in std_candidates:
        cc.std_flags = flags
        if _probe(cc, root, "int x = 1;\n", {}):
            break
    files_hn = {"inc1/p.h": "#include_next <p.h>\n", "inc2/p.h": "#define PV 7\n"}
    cc.features["has_include"] = _probe(cc, root, PROBES["has_include"], {"p.h": "#define PV 3\n"})
    cc.features["include_next"] = _probe(cc, root, PROBES["include_next"], files_hn)
    cc.features["embed"] = _probe(cc, root, PROBES["embed"], {"d.bin": "AB"})
    cc.features["includer_search"] = _probe(cc, root, PROBES["includer_search"],
                                            {"s/q.h": '#include "r.h"\n', "r.h": "#define PV 1\n"})
    cc.features["cmdline_define"] = True
    # Determinism: two identical reference compiles must give identical objects.
    # The pause makes a second-granularity timestamp in the object show up.
    a = _probe(cc, root, "int x = 42;\n", {}, keep_obj=True)
    time.sleep(1.2)
    b = _probe(cc, root, "int x = 42;\n", {}, keep_obj=True)
    cc.features["deterministic"] = bool(a) and a == b


def _probe(cc: Compiler, root: Path, src: str, files: Dict[str, str], keep_obj=False):
    d = root / f"probe-{cc.name}"
    shutil.rmtree(d, ignore_errors=True)
    (d / "out").mkdir(parents=True)
    for dd in INC_DIRS:
        (d / dd).mkdir(exist_ok=True)
    for rel, text in files.items():
        p = d / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    (d / "main.c").write_text(src)
    r = subprocess.run(cc.command([]), cwd=d, env=cc.env, capture_output=True)
    obj = d / "out" / cc.obj_name()
    if r.returncode != 0 or not obj.exists():
        return None if keep_obj else False
    return obj.read_bytes() if keep_obj else True


# --------------------------------------------------------------------------------------
# Scenario generation
# --------------------------------------------------------------------------------------

class Tree:
    """In-memory model of the project tree: relative path -> header record."""

    def __init__(self, rng: random.Random, feats: Dict[str, bool], msvc: bool):
        self.rng = rng
        self.feats = feats
        self.msvc = msvc
        self.files: Dict[str, dict] = {}   # rel path -> {id, val, body}
        self.optional: List[str] = []      # __has_include targets (may or may not exist)
        self.blob: Optional[str] = None
        self.defines: List[str] = []       # command-line -D
        self.next_id = 0
        self.main_lines: List[str] = []

    # header bodies -------------------------------------------------------------------
    def new_header(self, rel: str, body: Optional[List[str]] = None) -> dict:
        self.next_id += 1
        rec = {"id": self.next_id, "val": self.rng.randrange(100000, 999999), "body": body or []}
        self.files[rel] = rec
        return rec

    def render(self, rel: str) -> str:
        rec = self.files[rel]
        g = f"FCI_G_{rec['id']}"
        out = [f"/* {rel} */", f"#ifndef {g}", f"#define {g}"]
        out += rec["body"]
        out.append(f"int fci_sym_{rec['id']} = {rec['val']};")
        out.append("#endif")
        return "\n".join(out) + "\n"

    # generation ----------------------------------------------------------------------
    @staticmethod
    def dirname(rel: str) -> str:
        return os.path.dirname(rel).replace("\\", "/")

    def _free_name(self, d: str) -> str:
        names = [n for n in NAME_POOL if os.path.join(d, n).replace("\\", "/").lstrip("/")
                 not in self.files]
        if not names:
            return f"x{self.next_id + 1}.h"
        return self.rng.choice(names)

    @staticmethod
    def j(d: str, n: str) -> str:
        return f"{d}/{n}" if d else n

    def directives_for(self, cur_dir: str, stack: List[str], depth: int) -> List[str]:
        """Emit 0..3 include directives from a file living in cur_dir (stack = includer dirs)."""
        lines: List[str] = []
        k = self.rng.randint(1, 3) if depth < 3 else self.rng.randint(0, 1)
        for _ in range(k):
            kinds = ["same", "subdir", "angle", "quote_to_I", "relparent"]
            if self.msvc and self.feats.get("includer_search") and stack:
                kinds += ["includer", "includer"]
            if self.feats.get("include_next"):
                kinds.append("include_next")
            if self.feats.get("has_include"):
                kinds.append("has_include")
            kind = self.rng.choice(kinds)
            target, spelling, quoted = None, None, True
            if kind == "same":
                n = self._free_name(cur_dir)
                target, spelling = self.j(cur_dir, n), n
            elif kind == "subdir":
                sd = self.rng.choice(SUB_POOL)
                n = self._free_name(self.j(cur_dir, sd))
                target, spelling = self.j(self.j(cur_dir, sd), n), f"{sd}/{n}"
            elif kind == "relparent" and cur_dir:
                parent = self.dirname(cur_dir)
                n = self._free_name(parent)
                target, spelling = self.j(parent, n), f"../{n}"
            elif kind == "includer":
                # MSVC: "x.h" from sub/a.h also searches the dirs of a.h's includers.
                pd = self.rng.choice([s for s in stack if s != cur_dir] or [""])
                n = self._free_name(pd)
                if not any(self.j(d, n) in self.files for d in [cur_dir]):
                    target, spelling = self.j(pd, n), n
            elif kind in ("angle", "quote_to_I"):
                inc = self.rng.choice(INC_DIRS)
                n = self._free_name(inc)
                target, spelling, quoted = self.j(inc, n), n, kind == "quote_to_I"
            elif kind == "include_next":
                n = "n.h"
                if self.j("inc1", n) not in self.files:
                    self.new_header(self.j("inc1", n), ["#include_next <n.h>"])
                    self.new_header(self.j(self.rng.choice(["inc2", "inc3"]), n))
                lines.append("#include <n.h>")
                continue
            elif kind == "has_include":
                opt = self.j(cur_dir, f"opt{len(self.optional)}.h")
                self.optional.append(opt)
                if self.rng.random() < 0.5:
                    self.new_header(opt)
                spell = os.path.basename(opt)
                lines += [f'#if __has_include("{spell}")', f'#include "{spell}"', "#endif"]
                continue
            if target is None:
                continue
            if target not in self.files:
                rec = self.new_header(target)
                rec["body"] = self.directives_for(self.dirname(target), [cur_dir] + stack, depth + 1)
            inc = f'"{spelling}"' if quoted else f"<{spelling}>"
            roll = self.rng.random()
            if roll < 0.06:
                m = f"FCI_INC_{self.next_id}_{len(lines)}"
                lines += [f"#define {m} {inc}", f"#include {m}"]
            elif roll < 0.08 and not self.defines:
                m = "FCI_CMD_INC"
                self.defines.append(f"{m}={inc}")
                lines.append(f"#include {m}")
            else:
                lines.append(f"#include {inc}")
        return lines

    def generate(self) -> None:
        self.main_lines = self.directives_for("", [], 0)
        if self.feats.get("embed") and self.rng.random() < 0.5:
            self.blob = "data/blob.bin"
            self.files[self.blob] = {"id": 0, "val": self.rng.randrange(100000, 999999), "body": None}
        # Noise: headers nobody includes (changing them must not invalidate anything).
        self.new_header("noise/unused.h")

    def write(self, root: Path) -> None:
        for d in INC_DIRS + ["out"]:
            (root / d).mkdir(parents=True, exist_ok=True)
        src = ["/* generated by cachefuzz */"] + self.main_lines
        if self.blob:
            src += ["const unsigned char fci_blob[] = {", f'#embed "{self.blob}"', "};"]
        src.append("int fci_main_marker = 1;")
        (root / "main.c").write_text("\n".join(src) + "\n")
        for rel in self.files:
            self.write_file(root, rel)

    def write_file(self, root: Path, rel: str) -> None:
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        if rel == self.blob:
            p.write_bytes(str(self.files[rel]["val"]).encode())
        else:
            p.write_text(self.render(rel))

    # mutations -----------------------------------------------------------------------
    def mutate(self, root: Path) -> List[str]:
        ops = ["modify", "modify", "noop", "touch", "noise", "shadow", "shadow", "delete",
               "rename", "move", "optional"]
        if self.blob:
            ops.append("blob")
        done: List[str] = []
        for _ in range(self.rng.choice([1, 1, 2])):
            op = self.rng.choice(ops)
            desc = self._apply(op, root)
            if desc:
                done.append(desc)
        return done or ["noop"]

    def _headers(self) -> List[str]:
        return sorted(r for r in self.files if r != self.blob and not r.startswith("noise/"))

    def _apply(self, op: str, root: Path) -> Optional[str]:
        hs = self._headers()
        if op == "noop":
            return "noop"
        if op == "touch" and hs:
            rel = self.rng.choice(hs)
            os.utime(root / rel, None)
            return f"touch {rel}"
        if op == "noise":
            rec = self.files["noise/unused.h"]
            rec["val"] = self.rng.randrange(100000, 999999)
            self.write_file(root, "noise/unused.h")
            return "modify noise/unused.h (not included)"
        if op == "modify" and hs:
            rel = self.rng.choice(hs)
            # Same width => same file size: catches size-only change detection.
            self.files[rel]["val"] = self.rng.randrange(100000, 999999)
            self.write_file(root, rel)
            return f"modify {rel}"
        if op == "blob" and self.blob:
            self.files[self.blob]["val"] = self.rng.randrange(100000, 999999)
            self.write_file(root, self.blob)
            return f"modify {self.blob}"
        if op == "shadow" and hs:
            # Same file name, different dir that may be searched earlier.
            rel = self.rng.choice(hs)
            name = os.path.basename(rel)
            dirs = sorted({self.dirname(h) for h in hs} | set(INC_DIRS) | {""})
            dirs = [d for d in dirs if self.j(d, name) not in self.files]
            if not dirs:
                return None
            nd = self.rng.choice(dirs)
            self.new_header(self.j(nd, name))
            self.write_file(root, self.j(nd, name))
            return f"add shadow {self.j(nd, name)} (same name as {rel})"
        if op == "delete" and hs:
            rel = self.rng.choice(hs)
            (root / rel).unlink()
            del self.files[rel]
            return f"delete {rel}"
        if op == "rename" and hs:
            rel = self.rng.choice(hs)
            d = self.dirname(rel)
            free = [n for n in NAME_POOL if self.j(d, n) not in self.files]
            if not free:
                return None
            new = self.j(d, self.rng.choice(free))
            os.replace(root / rel, root / new)
            self.files[new] = self.files.pop(rel)
            return f"rename {rel} -> {new}"
        if op == "move" and hs:
            rel = self.rng.choice(hs)
            name = os.path.basename(rel)
            dirs = sorted({self.dirname(h) for h in hs} | set(INC_DIRS) | {""})
            dirs = [d for d in dirs if self.j(d, name) not in self.files]
            if not dirs:
                return None
            new = self.j(self.rng.choice(dirs), name)
            (root / new).parent.mkdir(parents=True, exist_ok=True)
            os.replace(root / rel, root / new)
            self.files[new] = self.files.pop(rel)
            return f"move {rel} -> {new}"
        if op == "optional" and self.optional:
            rel = self.rng.choice(self.optional)
            if rel in self.files:
                (root / rel).unlink()
                del self.files[rel]
                return f"delete optional {rel}"
            self.new_header(rel)
            self.write_file(root, rel)
            return f"add optional {rel} (__has_include target)"
        return None


# --------------------------------------------------------------------------------------
# Caches
# --------------------------------------------------------------------------------------

class Cache:
    name = "?"

    def __init__(self, exe: str):
        self.exe = exe

    def prepare(self, cache_dir: Path) -> None:
        cache_dir.mkdir(parents=True, exist_ok=True)

    def run(self, cc: Compiler, cmd: List[str], cwd: Path, cache_dir: Path):
        """Return (completed process, outcome) where outcome is hit|miss|uncacheable:<why>."""
        raise NotImplementedError


class FastCi(Cache):
    name = "fastci"
    extra_env: Dict[str, str] = {}

    def run(self, cc, cmd, cwd, cache_dir):
        env = dict(cc.env)
        for k in [k for k in env if k.upper().startswith("FASTCI_")]:
            env.pop(k)
        env.update(self.extra_env)
        env["FASTCI_CACHE_DIR"] = str(cache_dir)
        log = cache_dir / "stats.log"
        before = log.stat().st_size if log.exists() else 0
        r = subprocess.run([self.exe, "wrap", "--cache-dir", str(cache_dir), "--"] + cmd,
                           cwd=cwd, env=env, capture_output=True)
        outcome = "unknown"
        if log.exists():
            with open(log, "rb") as f:
                f.seek(before)
                lines = f.read().decode(errors="replace").splitlines()
            if lines:
                parts = lines[-1].split("\t")
                res = parts[1] if len(parts) > 1 else "?"
                why = parts[5] if len(parts) > 5 else ""
                outcome = {"hit": "hit", "rhit": "hit", "miss": "miss",
                           "fail": "fail"}.get(res, f"uncacheable:{why}")
        return r, outcome


class FastCiPP(FastCi):
    """FastCi with FASTCI_PP_CACHE=1: computed includes are keyed on preprocessed output."""
    name = "fastci-pp"
    extra_env = {"FASTCI_PP_CACHE": "1"}


class CCache(Cache):
    name = "ccache"

    def _stats(self, env, cwd):
        r = subprocess.run([self.exe, "--print-stats"], cwd=cwd, env=env,
                           capture_output=True, text=True)
        st = {}
        for line in r.stdout.splitlines():
            k, _, v = line.partition("\t")
            if v.strip().isdigit():
                st[k] = int(v)
        return st

    def run(self, cc, cmd, cwd, cache_dir):
        env = dict(cc.env)
        env["CCACHE_DIR"] = str(cache_dir)
        for k in ("CCACHE_BASEDIR", "CCACHE_SLOPPINESS", "CCACHE_DISABLE", "CCACHE_RECACHE"):
            env.pop(k, None)
        b = self._stats(env, cwd)
        r = subprocess.run([self.exe] + cmd, cwd=cwd, env=env, capture_output=True)
        a = self._stats(env, cwd)
        d = {k: a.get(k, 0) - b.get(k, 0) for k in a if a.get(k, 0) != b.get(k, 0)}
        if d.get("direct_cache_hit", 0) or d.get("preprocessed_cache_hit", 0):
            outcome = "hit"
        elif d.get("cache_miss", 0):
            outcome = "miss"
        elif r.returncode != 0 and (d.get("preprocessor_error", 0) or d.get("compile_failed", 0)):
            outcome = "fail"
        else:
            keys = [k for k in d if not k.startswith(("files_in_cache", "cache_size",
                                                      "stats_", "local_storage"))]
            outcome = "uncacheable:" + ",".join(sorted(keys))
        return r, outcome


class SCCache(Cache):
    name = "sccache"
    _lock = threading.Lock()   # one server: stats deltas need serial compiles

    def _stats(self, env):
        r = subprocess.run([self.exe, "--show-stats", "--stats-format=json"], env=env,
                           capture_output=True, text=True)
        try:
            s = json.loads(r.stdout).get("stats", {})
        except ValueError:
            return 0, 0
        hits = sum((s.get("cache_hits", {}) or {}).get("counts", {}).values())
        miss = sum((s.get("cache_misses", {}) or {}).get("counts", {}).values())
        return hits, miss, dict(s.get("not_cached", {}) or {})

    def run(self, cc, cmd, cwd, cache_dir):
        env = dict(cc.env)
        with self._lock:
            h0, m0, n0 = self._stats(env)
            r = subprocess.run([self.exe] + cmd, cwd=cwd, env=env, capture_output=True)
            h1, m1, n1 = self._stats(env)
        if h1 > h0:
            outcome = "hit"
        elif m1 > m0:
            outcome = "miss"
        elif r.returncode != 0:
            # sccache counts a failed compile under "compilation failures", not as
            # a hit or a miss: report it as a failure like the other caches.
            outcome = "fail"
        else:
            why = sorted(k for k in n1 if n1.get(k, 0) > n0.get(k, 0))
            outcome = "uncacheable:sccache" + (":" + ",".join(why) if why else "")
        return r, outcome


def find_caches(wanted: List[str], args) -> Tuple[List[Cache], List[str]]:
    caches: List[Cache] = []
    skipped: List[str] = []
    for name in wanted:
        if name in ("fastci", "fastci-pp"):
            exe = args.fastci or _first_existing([
                REPO / "build" / "Release" / "fastci.exe", REPO / "build" / "fastci",
                REPO / "build" / "fastci.exe"]) or shutil.which("fastci")
            if not exe:
                skipped.append(f"{name}: binary not found (build it or pass --fastci)")
                continue
            cls = FastCi if name == "fastci" else FastCiPP
            caches.append(cls(str(Path(exe).resolve())))
        elif name == "ccache":
            exe = args.ccache or shutil.which("ccache") or _first_existing(
                [Path(r"C:\msys64\mingw64\bin\ccache.exe"), Path(r"C:\msys64\ucrt64\bin\ccache.exe")]
                if IS_WIN else [])
            if not exe:
                skipped.append("ccache: not found on PATH (or pass --ccache)")
                continue
            caches.append(CCache(str(exe)))
        elif name == "sccache":
            exe = args.sccache or shutil.which("sccache")
            if not exe:
                skipped.append("sccache: not found on PATH (or pass --sccache)")
                continue
            caches.append(SCCache(str(exe)))
        else:
            skipped.append(f"{name}: unknown cache")
    return caches, skipped


def _first_existing(paths) -> Optional[str]:
    for p in paths:
        if Path(p).exists():
            return str(p)
    return None


# --------------------------------------------------------------------------------------
# Running a scenario
# --------------------------------------------------------------------------------------

@dataclass
class ToolStats:
    hits: int = 0
    misses: int = 0
    uncacheable: int = 0
    failed: int = 0               # compile failed (the reference normally failed too)
    wrong_hits: int = 0
    wrong_misses: int = 0         # miss whose object differs from the reference
    wrong_status: int = 0         # exit status disagrees with the reference
    good_hits: int = 0
    reuse_opportunities: int = 0  # steps whose reference object was seen before
    bad_scenarios: int = 0        # scenarios with at least one wrong hit
    uncacheable_why: Dict[str, int] = field(default_factory=dict)

    def add(self, o: "ToolStats") -> None:
        if o.wrong_hits:
            self.bad_scenarios += 1
        for k in ("hits", "misses", "uncacheable", "failed", "wrong_hits", "wrong_misses",
                  "wrong_status", "good_hits", "reuse_opportunities"):
            setattr(self, k, getattr(self, k) + getattr(o, k))
        for k, v in o.uncacheable_why.items():
            self.uncacheable_why[k] = self.uncacheable_why.get(k, 0) + v


@dataclass
class Finding:
    compiler: str
    cache: str
    scenario_seed: int
    step: int
    kind: str
    mutations: List[str]
    detail: str


def run_one(cc: Compiler, cmd: List[str], cwd: Path, cache: Optional[Cache], cache_dir: Path):
    obj = cwd / "out" / cc.obj_name()
    if obj.exists():
        obj.unlink()
    if cache is None:
        r = subprocess.run(cmd, cwd=cwd, env=cc.env, capture_output=True)
        outcome = "ref"
    else:
        r, outcome = cache.run(cc, cmd, cwd, cache_dir)
    data = obj.read_bytes() if (r.returncode == 0 and obj.exists()) else None
    msg = (r.stdout + r.stderr).decode(errors="replace").strip()
    return r.returncode, data, outcome, msg


def run_scenario(cc: Compiler, caches: List[Cache], seed: int, steps: int, work: Path,
                 keep: bool, verbose: bool):
    root = work / f"{cc.name}-{seed}"
    shutil.rmtree(root, ignore_errors=True)
    proj = root / "proj"
    stats = {c.name: ToolStats() for c in caches}
    findings: List[Finding] = []
    log: List[str] = []

    # Generate until the baseline compiles (deterministic: attempts follow the seed).
    rng = random.Random(seed)
    tree = None
    for _attempt in range(8):
        shutil.rmtree(proj, ignore_errors=True)
        proj.mkdir(parents=True)
        tree = Tree(rng, cc.features, cc.msvc_style)
        tree.generate()
        tree.write(proj)
        rc, _, _, _ = run_one(cc, cc.command(tree.defines), proj, None, root)
        if rc == 0:
            break
    else:
        return stats, findings, 0, ["baseline never compiled"]

    seen_ref: set = set()
    ref_fail_steps = 0
    for step in range(steps + 1):
        muts = ["baseline"] if step == 0 else tree.mutate(proj)
        cmd = cc.command(tree.defines)
        rrc, rdata, _, rmsg = run_one(cc, cmd, proj, None, root)
        if rrc != 0:
            ref_fail_steps += 1
        reusable = rdata is not None and rdata in seen_ref
        line = (f"[{cc.name} seed={seed} step={step}] {'; '.join(muts)} | ref rc={rrc}"
                f"{' (reusable)' if reusable else ''}")
        for c in caches:
            st = stats[c.name]
            crc, cdata, outcome, cmsg = run_one(cc, cmd, proj, c, root / f"cache-{c.name}")
            if reusable:
                st.reuse_opportunities += 1
            if outcome == "hit":
                st.hits += 1
            elif outcome == "miss":
                st.misses += 1
            elif outcome == "fail":
                st.failed += 1
            else:
                st.uncacheable += 1
                st.uncacheable_why[outcome] = st.uncacheable_why.get(outcome, 0) + 1
            kind = None
            if (crc == 0) != (rrc == 0):
                st.wrong_status += 1
                kind = "wrong-status" + ("-hit" if outcome == "hit" else "")
                if outcome == "hit":
                    st.wrong_hits += 1
            elif rrc == 0 and cdata != rdata:
                if outcome == "hit":
                    st.wrong_hits += 1
                    kind = "wrong-hit"
                else:
                    st.wrong_misses += 1
                    kind = "wrong-object-" + outcome.split(":")[0]
            elif outcome == "hit" and rrc == 0 and reusable:
                st.good_hits += 1
            line += f" | {c.name}: {outcome} rc={crc}{' ** ' + kind + ' **' if kind else ''}"
            if kind:
                ext = os.path.splitext(cc.obj_name())[1]
                if rdata is not None:
                    (root / f"step{step}-ref{ext}").write_bytes(rdata)
                if cdata is not None:
                    (root / f"step{step}-{c.name}{ext}").write_bytes(cdata)
                findings.append(Finding(cc.name, c.name, seed, step, kind, muts,
                                        f"ref rc={rrc}, cache rc={crc}, outcome={outcome}; "
                                        f"cache output: {cmsg[:300]}"))
        if rdata is not None:
            seen_ref.add(rdata)
        log.append(line)
        if verbose:
            print(line, flush=True)
            if rrc != 0:
                print("    ref: " + rmsg[:400].replace("\n", "\n    "), flush=True)

    if not keep and not findings:
        shutil.rmtree(root, ignore_errors=True)
    else:
        (root / "steps.log").write_text("\n".join(log) + "\n")
    return stats, findings, steps + 1, []


# --------------------------------------------------------------------------------------
# Main
# --------------------------------------------------------------------------------------

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--scenarios", type=int, default=30, help="scenarios per compiler")
    ap.add_argument("--steps", type=int, default=8, help="mutation steps per scenario")
    ap.add_argument("--seed", type=int, default=1, help="master seed (scenario seeds derive from it)")
    ap.add_argument("--scenario-seed", type=int, action="append",
                    help="run only this scenario seed (repeatable); use to reproduce a failure")
    ap.add_argument("--compilers", default="msvc,clang-cl,clang,gcc")
    ap.add_argument("--caches", default="fastci,fastci-pp,ccache,sccache")
    ap.add_argument("--fastci", help="path to fastci binary (default: build/Release/fastci[.exe])")
    ap.add_argument("--ccache", help="path to ccache")
    ap.add_argument("--sccache", help="path to sccache")
    ap.add_argument("--gcc", help="path to gcc")
    ap.add_argument("--work", help="work dir (default: a temp dir)")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument("--keep", action="store_true", help="keep every scenario dir (failing ones are always kept)")
    ap.add_argument("--json", help="write full results as JSON here")
    ap.add_argument("-v", "--verbose", action="store_true", help="print every step")
    args = ap.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors="replace")
        except AttributeError:
            pass

    work = Path(args.work or tempfile.mkdtemp(prefix="cachefuzz-")).resolve()
    work.mkdir(parents=True, exist_ok=True)

    compilers, skipped_cc = find_compilers([c.strip() for c in args.compilers.split(",") if c.strip()],
                                           args.gcc)
    caches, skipped_cache = find_caches([c.strip() for c in args.caches.split(",") if c.strip()], args)
    for s in skipped_cc + skipped_cache:
        print(f"SKIP {s}")
    if not compilers or not caches:
        print("nothing to run")
        return 2
    if any(isinstance(c, SCCache) for c in caches) and args.jobs > 1:
        print("note: sccache uses one shared server; its compiles are serialized")

    if args.scenario_seed:
        seeds = list(args.scenario_seed)
    else:
        mrng = random.Random(args.seed)
        seeds = [mrng.randrange(1, 2**31) for _ in range(args.scenarios)]

    print(f"work dir: {work}")
    print("caches:   " + ", ".join(f"{c.name}={c.exe}" for c in caches))
    results = {}
    all_findings: List[Finding] = []
    t0 = time.time()
    for cc in compilers:
        probe_features(cc, work)
        feats = ", ".join(k for k, v in cc.features.items() if v)
        print(f"\n== {cc.name}: {cc.exe}\n   std flags: {' '.join(cc.std_flags) or '-'}; features: {feats}")
        if not cc.features.get("deterministic"):
            print(f"SKIP {cc.name}: reference compiles are not byte-for-byte reproducible")
            continue
        tot = {c.name: ToolStats() for c in caches}
        nsteps = 0
        bad_baselines = 0
        with cf.ThreadPoolExecutor(max_workers=args.jobs) as ex:
            futs = {ex.submit(run_scenario, cc, caches, s, args.steps, work, args.keep,
                              args.verbose): s for s in seeds}
            for fut in cf.as_completed(futs):
                st, fnd, n, errs = fut.result()
                if errs:
                    bad_baselines += 1
                    print(f"   seed {futs[fut]}: {errs[0]}")
                nsteps += n
                for k, v in st.items():
                    tot[k].add(v)
                all_findings += fnd
                if not args.verbose:
                    print("." if not fnd else "F", end="", flush=True)
        print()
        results[cc.name] = {"scenarios": len(seeds) - bad_baselines, "steps": nsteps,
                            "features": cc.features, "tools": {k: v.__dict__ for k, v in tot.items()}}

    # ---- report --------------------------------------------------------------------
    print(f"\n==== cachefuzz summary (master seed {args.seed}, {time.time() - t0:.0f}s) ====")
    for ccn, r in results.items():
        parts = [f"{c.name} {r['tools'][c.name]['wrong_hits']}"
                 f" (in {r['tools'][c.name]['bad_scenarios']} scenari)" for c in caches]
        print(f"{ccn}: {r['scenarios']} scenari x {args.steps + 1} build, hit sbagliati: "
              + ", ".join(parts))
    print("(a wrong hit usually repeats on the following unchanged steps: the count is per "
          "build, the scenario count says how many independent trees were affected)\n")
    hdr = f"{'compiler':9} {'cache':9} {'steps':>6} {'hits':>6} {'miss':>6} {'uncach':>6} {'fail':>5} " \
          f"{'WRONG-HIT':>9} {'wrong-status':>12} {'wrong-obj-miss':>14} {'reuse%':>7}"
    print(hdr)
    print("-" * len(hdr))
    for ccn, r in results.items():
        for c in caches:
            t = r["tools"][c.name]
            reuse = (100.0 * t["good_hits"] / t["reuse_opportunities"]) if t["reuse_opportunities"] else 0.0
            print(f"{ccn:9} {c.name:9} {r['steps']:>6} {t['hits']:>6} {t['misses']:>6} "
                  f"{t['uncacheable']:>6} {t['failed']:>5} {t['wrong_hits']:>9} {t['wrong_status']:>12} "
                  f"{t['wrong_misses']:>14} {reuse:>6.1f}%")
            if t["uncacheable_why"]:
                why = ", ".join(f"{k.split(':', 1)[-1] or '?'} x{v}" for k, v in
                                sorted(t["uncacheable_why"].items(), key=lambda kv: -kv[1])[:4])
                print(f"{'':18} uncacheable: {why}")
    print("\nreuse% = correct hits / steps whose reference object already appeared earlier "
          "in the same scenario")

    if all_findings:
        print(f"\n==== {len(all_findings)} findings (reproduce with the command shown) ====")
        by_key: Dict[Tuple[str, str, int], List[Finding]] = {}
        for f in all_findings:
            by_key.setdefault((f.compiler, f.cache, f.scenario_seed), []).append(f)
        for (ccn, cn, s), fs in sorted(by_key.items()):
            f = fs[0]
            print(f"- {cn} on {ccn}, scenario seed {s}: {len(fs)} bad step(s); first at step "
                  f"{f.step} ({f.kind}) after: {'; '.join(f.mutations)}")
            print(f"    {f.detail[:240]}")
            print(f"    repro: python tools/cachefuzz/cachefuzz.py --compilers {ccn} --caches {cn} "
                  f"--scenario-seed {s} --steps {args.steps} --keep -v"
                  + (f' --fastci "{args.fastci}"' if args.fastci and cn.startswith("fastci") else ""))
            print(f"    tree:  {work / f'{ccn}-{s}'}")
    else:
        print("\nno findings")

    if args.json:
        Path(args.json).write_text(json.dumps({
            "master_seed": args.seed, "steps": args.steps, "seeds": seeds,
            "caches": {c.name: c.exe for c in caches}, "results": results,
            "skipped": skipped_cc + skipped_cache,
            "findings": [f.__dict__ for f in all_findings]}, indent=2))
    return 1 if any(f.kind.endswith("hit") for f in all_findings) else 0


if __name__ == "__main__":
    sys.exit(main())
