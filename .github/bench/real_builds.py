#!/usr/bin/env python3
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only
"""Real-world comparative build benchmarks (Python 3.8+, stdlib only).

Measures real end-to-end compilation workloads across cold builds, single-file
incremental builds, and clean cache-restored builds (simulating ephemeral CI runners):

  1. CMake + Ninja (32-TU C11 static lib + executable):
       - Baseline (CMake + Ninja, no cache)
       - ccache   (CMAKE_C_COMPILER_LAUNCHER=ccache) [when installed]
       - sccache  (CMAKE_C_COMPILER_LAUNCHER=sccache) [when installed]
       - FastCi   (CMAKE_C_COMPILER_LAUNCHER=fastci, plus
                   CMAKE_C_LINKER_LAUNCHER=fastci on GCC/Clang)
                   + FastCi DAG full restore

  2. Cargo (3-crate Rust workspace: core_math -> codec -> app_cli, offline --release):
       - Baseline (Cargo, no cache)
       - sccache  (RUSTC_WRAPPER=sccache) [when installed]
       - FastCi   (RUSTC_WRAPPER=fastci) + FastCi DAG full restore

  3. Java / Gradle (2-module offline Gradle project, 24 Java classes, --no-daemon):
       - Baseline Gradle cold / incremental
       - Gradle local --build-cache clean restore
       - FastCi DAG + CAS clean restore (bypasses JVM boot on cache hit)

Every build variant executes the produced binary / JAR and asserts its exact
deterministic checksum so cache hits are verified for correctness, not just speed.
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


IS_WIN = platform.system().lower() == "windows"
EXE_EXT = ".exe" if IS_WIN else ""


def tmp_workdir(prefix):
    base = os.environ.get("RUNNER_TEMP")
    if not base or not os.path.isdir(base):
        base = None
    return tempfile.mkdtemp(prefix=prefix, dir=base)


def run_cmd(cmd, cwd=None, env=None, check=True):
    t0 = time.perf_counter()
    proc = subprocess.run(
        cmd,
        cwd=cwd,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    dt_ms = (time.perf_counter() - t0) * 1000.0
    if check and proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-1500:]}\nSTDERR:\n{proc.stderr[-1500:]}"
        )
    return proc.stdout, proc.stderr, dt_ms, proc.returncode


def write_old(path, text, age_sec=10.0):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    ts = time.time() - age_sec
    os.utime(path, (ts, ts))


def clean_dir(path):
    if os.environ.get("FASTCI_BENCH_KEEP"):
        if os.path.exists(path):
            sys.stderr.write(f"[real_builds] keeping {path}\n")
        return
    if os.path.exists(path):
        shutil.rmtree(path, ignore_errors=True)


# ---------------------------------------------------------------------------
# 1. CMake + Ninja (32-TU C11 multi-module project)
# ---------------------------------------------------------------------------
def create_cmake_project(root, num_tus=32):
    write_old(
        os.path.join(root, "include", "common.h"),
        """#ifndef FCI_BENCH_COMMON_H
#define FCI_BENCH_COMMON_H
#include <stdint.h>
static inline uint64_t fci_mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
#endif
""",
    )

    for m in range(8):
        write_old(
            os.path.join(root, "include", f"mod_{m}.h"),
            f"""#ifndef FCI_BENCH_MOD_{m}_H
#define FCI_BENCH_MOD_{m}_H
#include "common.h"
#define MOD_{m}_SEED (0x{0x1020304050607000 + m * 0x13579bdf:016x}ULL)
static inline uint64_t mod_{m}_step(uint64_t a, uint64_t b) {{
    return fci_mix64(a ^ (b * (uint64_t){m * 17 + 3}) ^ MOD_{m}_SEED);
}}
#endif
""",
        )

    tu_names = []
    for i in range(num_tus):
        mod_a = i % 8
        mod_b = (i * 3 + 1) % 8
        fname = f"src/tu_{i:02d}.c"
        tu_names.append(fname)
        lines = [
            f'#include "mod_{mod_a}.h"',
            f'#include "mod_{mod_b}.h"',
            f"static const uint64_t k_tbl_{i}[64] = {{",
        ]
        for r in range(16):
            v0 = ((i + 1) * 0x9e3779b1 + r * 4 + 0) & 0xFFFFFFFF
            v1 = ((i + 1) * 0x85ebca77 + r * 4 + 1) & 0xFFFFFFFF
            v2 = ((i + 1) * 0xc2b2ae3d + r * 4 + 2) & 0xFFFFFFFF
            v3 = ((i + 1) * 0x27d4eb2f + r * 4 + 3) & 0xFFFFFFFF
            lines.append(f"  0x{v0:08x}ULL, 0x{v1:08x}ULL, 0x{v2:08x}ULL, 0x{v3:08x}ULL,")
        lines.append("};")
        for fn in range(4):
            lines.append(
                f"static uint64_t tu_{i:02d}_sub_{fn}(uint64_t x, uint64_t n) {{\n"
                f"    uint64_t acc = x ^ k_tbl_{i}[(n + {fn}U) & 63U];\n"
                f"    for (uint64_t k = 0; k < 16U; ++k) {{\n"
                f"        acc = mod_{mod_a}_step(acc, k_tbl_{i}[(k + {fn * 7}U) & 63U]);\n"
                f"        acc = mod_{mod_b}_step(acc, n + k + {i + fn}U);\n"
                f"    }}\n"
                f"    return acc;\n"
                f"}}"
            )
        lines.append(
            f"uint64_t tu_{i:02d}_eval(uint64_t seed) {{\n"
            f"    uint64_t v = seed ^ {i + 1}ULL;\n"
            f"    v = tu_{i:02d}_sub_0(v, 1ULL);\n"
            f"    v = tu_{i:02d}_sub_1(v, 2ULL);\n"
            f"    v = tu_{i:02d}_sub_2(v, 3ULL);\n"
            f"    v = tu_{i:02d}_sub_3(v, 4ULL);\n"
            f"    return v;\n"
            f"}}\n"
        )
        write_old(os.path.join(root, fname), "\n".join(lines))

    main_lines = [
        "#include <stdio.h>",
        "#include <stdint.h>",
        '#include "common.h"',
    ]
    for i in range(num_tus):
        main_lines.append(f"uint64_t tu_{i:02d}_eval(uint64_t seed);")
    main_lines.append("int main(void) {")
    main_lines.append("    uint64_t acc = 0x123456789abcdef0ULL;")
    for i in range(num_tus):
        main_lines.append(f"    acc ^= tu_{i:02d}_eval(acc + {i}ULL);")
    main_lines.append('    printf("C_OK:%016llx\\n", (unsigned long long)acc);')
    main_lines.append("    return 0;")
    main_lines.append("}")
    write_old(os.path.join(root, "src", "main.c"), "\n".join(main_lines) + "\n")

    sources_block = "\n  ".join(tu_names)
    cmake_txt = f"""cmake_minimum_required(VERSION 3.16)
project(fci_bench_c C)
set(CMAKE_C_STANDARD 17)
add_library(fci_core STATIC
  {sources_block}
)
target_include_directories(fci_core PUBLIC ${{CMAKE_CURRENT_SOURCE_DIR}}/include)
add_executable(fci_app src/main.c)
target_link_libraries(fci_app PRIVATE fci_core)
"""
    write_old(os.path.join(root, "CMakeLists.txt"), cmake_txt)


def bench_cmake_ninja(fastci_bin, c_compiler=None, linker_launcher=None):
    cmake = shutil.which("cmake")
    ninja = shutil.which("ninja")
    if not cmake or not ninja:
        return {"status": "skipped", "reason": "cmake or ninja not found"}

    num_tus = 32
    work = tmp_workdir("fci_real_cmake_")
    try:
        src_dir = os.path.join(work, "proj")
        create_cmake_project(src_dir, num_tus=num_tus)
        tu0_path = os.path.join(src_dir, "src", "tu_00.c")
        with open(tu0_path, "r", encoding="utf-8") as f:
            tu0_orig = f.read()

        def configure(bdir, launcher=None, linker=None, env=None):
            if os.environ.get("FASTCI_BENCH_KEEP") and os.path.isdir(bdir):
                # Keep mode preserves the cache for inspection, but a reused
                # build dir would not exercise the clean-restore phase.
                shutil.rmtree(bdir, ignore_errors=True)
            cmd = [
                cmake, "-S", src_dir, "-B", bdir,
                "-G", "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
            ]
            if c_compiler:
                cmd.append(f"-DCMAKE_C_COMPILER={c_compiler}")
            if launcher:
                cmd.append(f"-DCMAKE_C_COMPILER_LAUNCHER={launcher}")
            if linker:
                cmd.append(f"-DCMAKE_C_LINKER_LAUNCHER={linker}")
            if os.environ.get("FASTCI_BENCH_DEBUG"):
                sys.stderr.write("[real_builds] configure: " + " ".join(cmd) + "\n")
            _, _, cfg_ms, _ = run_cmd(cmd, env=env)
            if os.environ.get("FASTCI_BENCH_DEBUG"):
                cache_txt = os.path.join(bdir, "CMakeCache.txt")
                try:
                    with open(cache_txt, "r", encoding="utf-8") as f:
                        for line in f:
                            if line.startswith("CMAKE_BUILD_TYPE"):
                                sys.stderr.write("[real_builds] cache: " + line)
                except OSError:
                    pass
            return cfg_ms

        def build(bdir, env=None):
            # Measure the build tool, not CMake's launcher wrapper. Configure is
            # timed separately; invoking Ninja directly removes cmake.exe from
            # every cold/incremental/restore sample for all variants equally.
            _, _, ms, _ = run_cmd([ninja, "-C", bdir], env=env)
            return ms

        def run_app(bdir):
            exe = os.path.join(bdir, "fci_app" + EXE_EXT)
            out, _, _, _ = run_cmd([exe])
            return out.strip()

        def dbg_state(tag, bdir, cdir):
            if not os.environ.get("FASTCI_BENCH_DEBUG"):
                return
            try:
                with open(os.path.join(bdir, ".ninja_log"), "r", encoding="utf-8", errors="replace") as f:
                    lines = f.readlines()[-5:]
                sys.stderr.write(f"[DEBUG] {tag} ninja_log: " + " | ".join(x.strip() for x in lines) + "\n")
                sl = os.path.join(cdir, "stats.log")
                if os.path.isfile(sl):
                    with open(sl, "r", encoding="utf-8", errors="replace") as f:
                        ll = [x.strip() for x in f if "link" in x]
                    sys.stderr.write(f"[DEBUG] {tag} link stats: " + " | ".join(ll[-8:]) + "\n")
                ld = os.path.join(cdir, "linkdirs")
                sys.stderr.write(f"[DEBUG] {tag} linkdirs: {sorted(os.listdir(ld)) if os.path.isdir(ld) else None}\n")
                tr = os.path.join(cdir, "linktrace.log")
                if os.path.isfile(tr):
                    with open(tr, "r", encoding="utf-8", errors="replace") as f:
                        for line in f:
                            sys.stderr.write(f"[LTRACE {tag}] {line.rstrip()}\n")
                if os.path.isfile(sl):
                    agg = {}
                    with open(sl, "r", encoding="utf-8", errors="replace") as f:
                        for line in f:
                            parts = line.rstrip("\n").split("\t")
                            if len(parts) < 5:
                                continue
                            try:
                                ex, tot = int(parts[3]), int(parts[4])
                            except ValueError:
                                continue
                            a = agg.setdefault((parts[1], parts[2]), [0, 0, 0, 0])
                            a[0] += 1
                            a[1] += ex
                            a[2] += tot
                            a[3] = max(a[3], tot)
                    txt = "; ".join(
                        f"{k[0]}/{k[1]} n={v[0]} exec={v[1]/1e6:.1f} total={v[2]/1e6:.1f} max={v[3]/1e6:.1f}"
                        for k, v in sorted(agg.items())
                    )
                    sys.stderr.write(f"[DEBUG] {tag} stats: {txt}\n")
                import hashlib
                for rel in ("libfci_core.a", os.path.join("CMakeFiles", "fci_app.dir", "src", "main.c.o")):
                    p = os.path.join(bdir, rel)
                    if os.path.isfile(p):
                        with open(p, "rb") as f:
                            sys.stderr.write(f"[DEBUG] {tag} sha256 {rel}: {hashlib.sha256(f.read()).hexdigest()[:16]}\n")
            except Exception as exc:
                sys.stderr.write(f"[DEBUG] {tag} err: {exc}\n")

        def dbg_link_cmd(bdir):
            if not os.environ.get("FASTCI_BENCH_DEBUG"):
                return
            out, _, _, _ = run_cmd([ninja, "-C", bdir, "-t", "commands", "fci_app"], check=False)
            sys.stderr.write("[DEBUG] link command: " + out.strip() + "\n")

        def reset_tu0():
            write_old(tu0_path, tu0_orig, age_sec=10.0)

        def mutate_tu0():
            with open(tu0_path, "w", encoding="utf-8", newline="\n") as f:
                f.write(tu0_orig.replace("seed ^ 1ULL", "seed ^ 999ULL"))

        # --- Variant A: CMake + Ninja baseline (no cache) ---
        b_base = os.path.join(work, "build-base")
        reset_tu0()
        cfg_ms = configure(b_base)
        base_cold = build(b_base)
        chk_orig = run_app(b_base)

        mutate_tu0()
        base_inc = build(b_base)
        chk_mut = run_app(b_base)
        if chk_mut == chk_orig:
            raise RuntimeError("CMake incremental edit did not change checksum")

        reset_tu0()
        clean_dir(b_base)
        configure(b_base)
        base_clean = build(b_base)
        if run_app(b_base) != chk_orig:
            raise RuntimeError("CMake clean rebuild checksum mismatch")
        clean_dir(b_base)

        # --- Variant B: CMake + Ninja + ccache (if installed) ---
        ccache_res = {"status": "skipped", "reason": "ccache not installed"}
        ccache_bin = shutil.which("ccache")
        if ccache_bin:
            cc_dir = os.path.join(work, "ccache-store")
            os.makedirs(cc_dir, exist_ok=True)
            cc_env = os.environ.copy()
            cc_env["CCACHE_DIR"] = cc_dir
            cc_env["CCACHE_NOHASHDIR"] = "1"
            b_cc = os.path.join(work, "build-ccache")
            try:
                reset_tu0()
                configure(b_cc, launcher=ccache_bin, env=cc_env)
                cc_cold = build(b_cc, env=cc_env)
                if run_app(b_cc) != chk_orig:
                    raise RuntimeError("ccache cold checksum mismatch")

                mutate_tu0()
                cc_inc = build(b_cc, env=cc_env)
                if run_app(b_cc) != chk_mut:
                    raise RuntimeError("ccache incremental checksum mismatch")

                reset_tu0()
                clean_dir(b_cc)
                configure(b_cc, launcher=ccache_bin, env=cc_env)
                cc_rest = build(b_cc, env=cc_env)
                if run_app(b_cc) != chk_orig:
                    raise RuntimeError("ccache restored checksum mismatch")

                ccache_res = {
                    "status": "ok",
                    "cold_ms": round(cc_cold, 2),
                    "incremental_ms": round(cc_inc, 2),
                    "cache_restored_ms": round(cc_rest, 2),
                }
            except Exception as exc:
                ccache_res = {"status": "skipped", "reason": str(exc)[:180]}
            finally:
                clean_dir(b_cc)

        # --- Variant B2: CMake + Ninja + sccache (if installed) ---
        sccache_res = {"status": "skipped", "reason": "sccache not installed"}
        sccache_bin = shutil.which("sccache")
        if sccache_bin:
            sc_dir = os.path.join(work, "sccache-cmake-store")
            os.makedirs(sc_dir, exist_ok=True)
            sc_env = os.environ.copy()
            sc_env["SCCACHE_DIR"] = sc_dir
            sc_env["SCCACHE_IDLE_TIMEOUT"] = "60"
            b_sc = os.path.join(work, "build-sccache")
            run_cmd([sccache_bin, "--stop-server"], env=sc_env, check=False)
            run_cmd([sccache_bin, "--start-server"], env=sc_env, check=False)
            try:
                reset_tu0()
                configure(b_sc, launcher=sccache_bin, env=sc_env)
                sc_cold = build(b_sc, env=sc_env)
                if run_app(b_sc) != chk_orig:
                    raise RuntimeError("sccache cold checksum mismatch")

                mutate_tu0()
                sc_inc = build(b_sc, env=sc_env)
                if run_app(b_sc) != chk_mut:
                    raise RuntimeError("sccache incremental checksum mismatch")

                reset_tu0()
                clean_dir(b_sc)
                configure(b_sc, launcher=sccache_bin, env=sc_env)
                sc_rest = build(b_sc, env=sc_env)
                if run_app(b_sc) != chk_orig:
                    raise RuntimeError("sccache restored checksum mismatch")

                sccache_res = {
                    "status": "ok",
                    "cold_ms": round(sc_cold, 2),
                    "incremental_ms": round(sc_inc, 2),
                    "cache_restored_ms": round(sc_rest, 2),
                }
            except Exception as exc:
                sccache_res = {"status": "skipped", "reason": str(exc)[:180]}
            finally:
                clean_dir(b_sc)
                run_cmd([sccache_bin, "--stop-server"], env=sc_env, check=False)

        # --- Variant C: CMake + Ninja + FastCi (CMAKE_C_COMPILER_LAUNCHER=fastci) ---
        fci_cache = os.path.join(work, "fastci-cc-cache")
        os.makedirs(fci_cache, exist_ok=True)
        fci_env = os.environ.copy()
        fci_env["FASTCI_CACHE_DIR"] = fci_cache
        b_fci = os.path.join(work, "build-fastci")

        reset_tu0()
        configure(b_fci, launcher=fastci_bin, linker=linker_launcher, env=fci_env)
        fci_cold = build(b_fci, env=fci_env)
        if run_app(b_fci) != chk_orig:
            raise RuntimeError("FastCi CMake cold checksum mismatch")
        if os.environ.get("FASTCI_BENCH_DEBUG"):
            sys.stderr.write("[DEBUG] cmake version: " + run_cmd([cmake, "--version"], check=False)[0].splitlines()[0] + "\n")
            dbg_link_cmd(b_fci)
            dbg_state("cold", b_fci, fci_cache)

        mutate_tu0()
        fci_inc = build(b_fci, env=fci_env)
        if run_app(b_fci) != chk_mut:
            raise RuntimeError("FastCi CMake incremental checksum mismatch")
        dbg_state("inc", b_fci, fci_cache)

        reset_tu0()
        clean_dir(b_fci)
        configure(b_fci, launcher=fastci_bin, linker=linker_launcher, env=fci_env)
        fci_rest = build(b_fci, env=fci_env)
        if run_app(b_fci) != chk_orig:
            raise RuntimeError("FastCi CMake cache-restored checksum mismatch")
        dbg_state("rest", b_fci, fci_cache)

        # --- Variant D: FastCi DAG full artifact restore (skips CMake + Ninja + link on hit) ---
        dag_rel_build = "build-dag"
        dag_bin_rel = f"{dag_rel_build}/fci_app{EXE_EXT}"
        cfg_cmd = [cmake, "-S", ".", "-B", dag_rel_build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
        if c_compiler:
            cfg_cmd.append(f"-DCMAKE_C_COMPILER={c_compiler}")
        manifest = {
            "version": "1",
            "name": "cmake-ninja-dag",
            "cache_dir": os.path.join(work, "fastci-dag-cas"),
            "jobs": [
                {
                    "id": "build-app",
                    "cmd": [
                        sys.executable, "-c",
                        "import subprocess,sys; "
                        f"subprocess.check_call({cfg_cmd!r}); "
                        f"subprocess.check_call({[cmake, '--build', dag_rel_build]!r})",
                    ],
                    "inputs": ["CMakeLists.txt", "include", "src"],
                    "outputs": [dag_bin_rel],
                }
            ],
        }
        mpath = os.path.join(src_dir, "fastci.json")
        with open(mpath, "w", encoding="utf-8") as f:
            json.dump(manifest, f)

        rep_cold = os.path.join(work, "dag_cold.json")
        rep_warm = os.path.join(work, "dag_warm.json")
        run_cmd([fastci_bin, "run", "-f", mpath, "--report", rep_cold], cwd=src_dir)
        clean_dir(os.path.join(src_dir, dag_rel_build))
        _, _, dag_proc_ms, _ = run_cmd(
            [fastci_bin, "run", "-f", mpath, "--report", rep_warm], cwd=src_dir
        )
        with open(rep_warm, "r", encoding="utf-8") as f:
            wrep = json.load(f)
        if wrep.get("jobs_cached", 0) != 1:
            raise RuntimeError("FastCi DAG CMake restore did not hit cache")
        if run_app(os.path.join(src_dir, dag_rel_build)) != chk_orig:
            raise RuntimeError("FastCi DAG CMake restored binary checksum mismatch")

        return {
            "status": "ok",
            "tus": num_tus,
            "baseline": {
                "configure_ms": round(cfg_ms, 2),
                "cold_ms": round(base_cold, 2),
                "incremental_ms": round(base_inc, 2),
                "clean_rebuild_ms": round(base_clean, 2),
            },
            "ccache": ccache_res,
            "sccache": sccache_res,
            "fastci": {
                "cold_ms": round(fci_cold, 2),
                "incremental_ms": round(fci_inc, 2),
                "cache_restored_ms": round(fci_rest, 2),
                "dag_restore_ms": round(wrep["wall_ms"], 2),
                "dag_proc_ms": round(dag_proc_ms, 2),
            },
        }
    finally:
        clean_dir(work)


# ---------------------------------------------------------------------------
# 2. Cargo (3-crate Rust workspace: core_math -> codec -> app_cli)
# ---------------------------------------------------------------------------
def create_cargo_workspace(root):
    write_old(
        os.path.join(root, "Cargo.toml"),
        """[workspace]
members = ["core_math", "codec", "app_cli"]
resolver = "2"
""",
    )

    # Crate 1: core_math
    write_old(
        os.path.join(root, "core_math", "Cargo.toml"),
        """[package]
name = "core_math"
version = "0.1.0"
edition = "2021"
""",
    )
    write_old(
        os.path.join(root, "core_math", "src", "poly.rs"),
        """#[inline(never)]
pub fn eval_poly(coeffs: &[u64], x: u64) -> u64 {
    let mut acc = 0u64;
    for &c in coeffs.iter().rev() {
        acc = acc.wrapping_mul(x).wrapping_add(c);
    }
    acc
}

#[inline(never)]
pub fn poly_batch(seed: u64, rounds: usize) -> u64 {
    let mut c = [0u64; 16];
    for (i, slot) in c.iter_mut().enumerate() {
        *slot = seed.wrapping_mul((i as u64 + 1).wrapping_mul(0x9e3779b97f4a7c15));
    }
    let mut acc = seed;
    for r in 0..rounds {
        acc ^= eval_poly(&c, (r as u64).wrapping_add(3));
        c[r & 15] = c[r & 15].rotate_left(7) ^ acc;
    }
    acc
}
""",
    )
    write_old(
        os.path.join(root, "core_math", "src", "matrix.rs"),
        """#[inline(never)]
pub fn mat_mul_4x4(a: &[u64; 16], b: &[u64; 16]) -> [u64; 16] {
    let mut out = [0u64; 16];
    for i in 0..4 {
        for j in 0..4 {
            let mut sum = 0u64;
            for k in 0..4 {
                sum = sum.wrapping_add(a[i * 4 + k].wrapping_mul(b[k * 4 + j]));
            }
            out[i * 4 + j] = sum;
        }
    }
    out
}

#[inline(never)]
pub fn mat_chain(seed: u64, steps: usize) -> u64 {
    let mut m = [0u64; 16];
    for i in 0..16 {
        m[i] = seed.wrapping_add((i as u64 + 1) * 0x517cc1b727220a95);
    }
    let b = m;
    for _ in 0..steps {
        m = mat_mul_4x4(&m, &b);
    }
    m.iter().fold(0u64, |acc, &v| acc ^ v.rotate_right(13))
}
""",
    )
    write_old(
        os.path.join(root, "core_math", "src", "lib.rs"),
        """pub mod matrix;
pub mod poly;

#[inline(never)]
pub fn mix64(mut x: u64) -> u64 {
    x ^= x >> 30;
    x = x.wrapping_mul(0xbf58476d1ce4e5b9);
    x ^= x >> 27;
    x = x.wrapping_mul(0x94d049bb133111eb);
    x ^ (x >> 31)
}

#[inline(never)]
pub fn compute_core(seed: u64) -> u64 {
    let a = poly::poly_batch(seed, 32);
    let b = matrix::mat_chain(a, 8);
    mix64(a ^ b)
}
""",
    )

    # Crate 2: codec (depends on core_math)
    write_old(
        os.path.join(root, "codec", "Cargo.toml"),
        """[package]
name = "codec"
version = "0.1.0"
edition = "2021"

[dependencies]
core_math = { path = "../core_math" }
""",
    )
    write_old(
        os.path.join(root, "codec", "src", "rle.rs"),
        """#[inline(never)]
pub fn encode_rle(input: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(input.len());
    let mut i = 0;
    while i < input.len() {
        let b = input[i];
        let mut run = 1u8;
        while i + (run as usize) < input.len() && input[i + (run as usize)] == b && run < 255 {
            run += 1;
        }
        out.push(run);
        out.push(b);
        i += run as usize;
    }
    out
}

#[inline(never)]
pub fn decode_rle(input: &[u8]) -> Vec<u8> {
    let mut out = Vec::new();
    let mut i = 0;
    while i + 1 < input.len() {
        let run = input[i] as usize;
        let b = input[i + 1];
        for _ in 0..run {
            out.push(b);
        }
        i += 2;
    }
    out
}
""",
    )
    write_old(
        os.path.join(root, "codec", "src", "lib.rs"),
        """pub mod rle;

#[inline(never)]
pub fn frame_checksum(seed: u64, count: usize) -> u64 {
    let mut buf = Vec::with_capacity(count);
    let mut cur = core_math::compute_core(seed);
    for i in 0..count {
        if i % 5 == 0 {
            cur = core_math::mix64(cur ^ (i as u64));
        }
        buf.push((cur & 0xFF) as u8);
    }
    let enc = rle::encode_rle(&buf);
    let dec = rle::decode_rle(&enc);
    assert_eq!(buf, dec);
    enc.iter().enumerate().fold(cur, |acc, (idx, &b)| {
        core_math::mix64(acc ^ ((b as u64) << ((idx & 7) * 8)))
    })
}
""",
    )

    # Crate 3: app_cli (binary crate depending on core_math + codec)
    write_old(
        os.path.join(root, "app_cli", "Cargo.toml"),
        """[package]
name = "app_cli"
version = "0.1.0"
edition = "2021"

[dependencies]
core_math = { path = "../core_math" }
codec = { path = "../codec" }
""",
    )
    write_old(
        os.path.join(root, "app_cli", "src", "main.rs"),
        """const APP_SEED: u64 = 0x1122334455667788;

fn main() {
    let c1 = core_math::compute_core(APP_SEED);
    let c2 = codec::frame_checksum(c1, 256);
    println!("RS_OK:{:016x}", c1 ^ c2);
}
""",
    )


def bench_cargo(fastci_bin):
    cargo = shutil.which("cargo")
    rustc = shutil.which("rustc")
    if not cargo or not rustc:
        return {"status": "skipped", "reason": "cargo or rustc not found"}

    rver_out, _, _, _ = run_cmd([rustc, "--version"])
    rustc_ver = rver_out.strip()

    work = tmp_workdir("fci_real_cargo_")
    try:
        ws = os.path.join(work, "ws")
        create_cargo_workspace(ws)
        main_rs = os.path.join(ws, "app_cli", "src", "main.rs")
        with open(main_rs, "r", encoding="utf-8") as f:
            main_orig = f.read()

        def reset_main():
            write_old(main_rs, main_orig, age_sec=10.0)

        def mutate_main():
            with open(main_rs, "w", encoding="utf-8", newline="\n") as f:
                f.write(main_orig.replace("0x1122334455667788", "0x9988776655443322"))

        def run_bin():
            exe = os.path.join(ws, "target", "release", "app_cli" + EXE_EXT)
            out, _, _, _ = run_cmd([exe])
            return out.strip()

        def cargo_build(env=None):
            _, _, ms, _ = run_cmd([cargo, "build", "--release", "--offline"], cwd=ws, env=env)
            return ms

        def cargo_clean():
            clean_dir(os.path.join(ws, "target"))

        # --- Warmup (untimed): load rustup/rustc into OS page cache so all
        #     cold builds compare apples-to-apples without first-run bias ---
        base_env = os.environ.copy()
        base_env.pop("RUSTC_WRAPPER", None)
        reset_main()
        cargo_clean()
        cargo_build(env=base_env)
        cargo_clean()

        # --- Variant A: Cargo baseline (no cache) ---
        reset_main()
        cargo_clean()
        base_cold = cargo_build(env=base_env)
        chk_orig = run_bin()

        mutate_main()
        base_inc = cargo_build(env=base_env)
        chk_mut = run_bin()
        if chk_mut == chk_orig:
            raise RuntimeError("Cargo incremental edit did not change checksum")

        reset_main()
        cargo_clean()
        base_clean = cargo_build(env=base_env)
        if run_bin() != chk_orig:
            raise RuntimeError("Cargo clean rebuild checksum mismatch")
        cargo_clean()

        # --- Variant B: Cargo + sccache (when installed) ---
        sccache_res = {"status": "skipped", "reason": "sccache not installed"}
        sccache_bin = shutil.which("sccache")
        if sccache_bin:
            sc_dir = os.path.join(work, "sccache-store")
            os.makedirs(sc_dir, exist_ok=True)
            sc_env = base_env.copy()
            sc_env["RUSTC_WRAPPER"] = sccache_bin
            sc_env["SCCACHE_DIR"] = sc_dir
            sc_env["SCCACHE_IDLE_TIMEOUT"] = "60"
            try:
                run_cmd([sccache_bin, "--stop-server"], env=sc_env, check=False)
                run_cmd([sccache_bin, "--start-server"], env=sc_env, check=False)
                reset_main()
                cargo_clean()
                sc_cold = cargo_build(env=sc_env)
                if run_bin() != chk_orig:
                    raise RuntimeError("sccache cold checksum mismatch")

                mutate_main()
                sc_inc = cargo_build(env=sc_env)
                if run_bin() != chk_mut:
                    raise RuntimeError("sccache incremental checksum mismatch")

                reset_main()
                cargo_clean()
                sc_rest = cargo_build(env=sc_env)
                if run_bin() != chk_orig:
                    raise RuntimeError("sccache cache-restored checksum mismatch")

                sccache_res = {
                    "status": "ok",
                    "cold_ms": round(sc_cold, 2),
                    "incremental_ms": round(sc_inc, 2),
                    "cache_restored_ms": round(sc_rest, 2),
                }
            except Exception as exc:
                sccache_res = {"status": "skipped", "reason": str(exc)[:180]}
            finally:
                run_cmd([sccache_bin, "--stop-server"], env=sc_env, check=False)
                cargo_clean()

        # --- Variant C: Cargo + FastCi (RUSTC_WRAPPER=fastci) ---
        fci_cache = os.path.join(work, "fastci-cargo-cache")
        os.makedirs(fci_cache, exist_ok=True)
        fci_env = base_env.copy()
        fci_env["RUSTC_WRAPPER"] = fastci_bin
        fci_env["FASTCI_CACHE_DIR"] = fci_cache

        reset_main()
        cargo_clean()
        fci_cold = cargo_build(env=fci_env)
        if run_bin() != chk_orig:
            raise RuntimeError("FastCi Cargo cold checksum mismatch")

        mutate_main()
        fci_inc = cargo_build(env=fci_env)
        if run_bin() != chk_mut:
            raise RuntimeError("FastCi Cargo incremental checksum mismatch")

        reset_main()
        cargo_clean()
        fci_rest = cargo_build(env=fci_env)
        if run_bin() != chk_orig:
            raise RuntimeError("FastCi Cargo cache-restored checksum mismatch")

        # --- Variant D: FastCi DAG full artifact restore ---
        cargo_clean()
        bin_rel = f"target/release/app_cli{EXE_EXT}"
        manifest = {
            "version": "1",
            "name": "cargo-dag",
            "cache_dir": os.path.join(work, "fastci-cargo-dag-cas"),
            "jobs": [
                {
                    "id": "cargo-release",
                    "cmd": [cargo, "build", "--release", "--offline"],
                    "inputs": [
                        "Cargo.toml",
                        "core_math/Cargo.toml", "core_math/src",
                        "codec/Cargo.toml", "codec/src",
                        "app_cli/Cargo.toml", "app_cli/src",
                    ],
                    "outputs": [bin_rel],
                }
            ],
        }
        mpath = os.path.join(ws, "fastci.json")
        with open(mpath, "w", encoding="utf-8") as f:
            json.dump(manifest, f)

        rep_cold = os.path.join(work, "cargo_dag_cold.json")
        rep_warm = os.path.join(work, "cargo_dag_warm.json")
        run_cmd([fastci_bin, "run", "-f", mpath, "--report", rep_cold], cwd=ws, env=base_env)
        cargo_clean()
        _, _, dag_proc_ms, _ = run_cmd(
            [fastci_bin, "run", "-f", mpath, "--report", rep_warm], cwd=ws, env=base_env
        )
        with open(rep_warm, "r", encoding="utf-8") as f:
            wrep = json.load(f)
        if wrep.get("jobs_cached", 0) != 1:
            raise RuntimeError("FastCi DAG Cargo restore did not hit cache")
        if run_bin() != chk_orig:
            raise RuntimeError("FastCi DAG Cargo restored binary checksum mismatch")

        return {
            "status": "ok",
            "crates": 3,
            "rustc_version": rustc_ver,
            "baseline": {
                "cold_ms": round(base_cold, 2),
                "incremental_ms": round(base_inc, 2),
                "clean_rebuild_ms": round(base_clean, 2),
            },
            "sccache": sccache_res,
            "fastci": {
                "cold_ms": round(fci_cold, 2),
                "incremental_ms": round(fci_inc, 2),
                "cache_restored_ms": round(fci_rest, 2),
                "dag_restore_ms": round(wrep["wall_ms"], 2),
                "dag_proc_ms": round(dag_proc_ms, 2),
            },
        }
    finally:
        clean_dir(work)


# ---------------------------------------------------------------------------
# 3. Java / Gradle (2-module offline Gradle project, 24 classes)
# ---------------------------------------------------------------------------
def create_gradle_project(root):
    write_old(
        os.path.join(root, "settings.gradle"),
        "rootProject.name = 'fastci-gradle-bench'\ninclude 'core', 'app'\n",
    )
    write_old(
        os.path.join(root, "core", "build.gradle"),
        "plugins { id 'java-library' }\n",
    )
    write_old(
        os.path.join(root, "app", "build.gradle"),
        "plugins { id 'java' }\ndependencies { implementation project(':core') }\n",
    )

    for i in range(16):
        write_old(
            os.path.join(root, "core", "src", "main", "java", "core", f"Core{i:02d}.java"),
            f"""package core;
public final class Core{i:02d} {{
    public static long compute(long seed) {{
        long x = seed ^ 0x{(i + 1) * 0x1020304050607:016x}L;
        for (int k = 0; k < 32; k++) {{
            x ^= (x >>> 30);
            x *= 0xbf58476d1ce4e5b9L;
            x ^= (x >>> 27);
            x += (long)(k + {i + 1});
        }}
        return x;
    }}
}}
""",
        )

    for i in range(7):
        c_a = (i * 2) % 16
        c_b = (i * 2 + 1) % 16
        write_old(
            os.path.join(root, "app", "src", "main", "java", "app", f"App{i:02d}.java"),
            f"""package app;
import core.Core{c_a:02d};
import core.Core{c_b:02d};
public final class App{i:02d} {{
    public static long run(long seed) {{
        return Core{c_a:02d}.compute(seed) ^ Core{c_b:02d}.compute(seed + {i + 1}L);
    }}
}}
""",
        )

    calls = "\n        ".join(f"acc ^= App{i:02d}.run(acc + {i}L);" for i in range(7))
    write_old(
        os.path.join(root, "app", "src", "main", "java", "app", "Main.java"),
        f"""package app;
import core.Core15;
public final class Main {{
    private static final long SEED = 0x2468ace013579bdfL;
    public static void main(String[] args) {{
        long acc = Core15.compute(SEED);
        {calls}
        System.out.printf("JAVA_OK:%016x%n", acc);
    }}
}}
""",
    )


def bench_gradle(fastci_bin):
    gradle = shutil.which("gradle")
    java = shutil.which("java")
    if not gradle or not java:
        return {"status": "skipped", "reason": "gradle or java not found"}

    work = tmp_workdir("fci_real_gradle_")
    try:
        proj = os.path.join(work, "proj")
        ghome = os.path.join(work, "gradle-home")
        os.makedirs(ghome, exist_ok=True)
        create_gradle_project(proj)

        g_env = os.environ.copy()
        g_env["GRADLE_USER_HOME"] = ghome

        def g_cmd(extra):
            if IS_WIN:
                return ["cmd.exe", "/c", gradle] + extra
            return [gradle] + extra

        # Warm GRADLE_USER_HOME metadata (untimed) & record version
        v_out, _, _, _ = run_cmd(g_cmd(["--version", "--no-daemon"]), cwd=proj, env=g_env)
        gver = ""
        for ln in v_out.splitlines():
            if ln.strip().startswith("Gradle "):
                gver = ln.strip()
                break

        main_java = os.path.join(proj, "app", "src", "main", "java", "app", "Main.java")
        with open(main_java, "r", encoding="utf-8") as f:
            main_orig = f.read()

        def reset_main():
            write_old(main_java, main_orig, age_sec=10.0)

        def mutate_main():
            with open(main_java, "w", encoding="utf-8", newline="\n") as f:
                f.write(main_orig.replace("0x2468ace013579bdfL", "0x13579bdf2468ace0L"))

        def clean_builds():
            clean_dir(os.path.join(proj, "core", "build"))
            clean_dir(os.path.join(proj, "app", "build"))

        def run_jar():
            sep = ";" if IS_WIN else ":"
            cp = (
                os.path.join(proj, "core", "build", "libs", "core.jar")
                + sep
                + os.path.join(proj, "app", "build", "libs", "app.jar")
            )
            out, _, _, _ = run_cmd([java, "-cp", cp, "app.Main"])
            return out.strip()

        # 0. Warmup (untimed): unpack Gradle distro & plugin caches once so
        #    baseline cold vs FastCi cold compare apples-to-apples
        reset_main()
        clean_builds()
        run_cmd(
            g_cmd(["assemble", "--no-daemon", "--offline", "--no-build-cache"]),
            cwd=proj, env=g_env,
        )
        clean_builds()

        # 1. Gradle cold (--no-daemon --offline --no-build-cache)
        reset_main()
        clean_builds()
        _, _, g_cold, _ = run_cmd(
            g_cmd(["assemble", "--no-daemon", "--offline", "--no-build-cache"]),
            cwd=proj, env=g_env,
        )
        chk_orig = run_jar()

        # 2. Gradle incremental (1 class mutated)
        mutate_main()
        _, _, g_inc, _ = run_cmd(
            g_cmd(["assemble", "--no-daemon", "--offline", "--no-build-cache"]),
            cwd=proj, env=g_env,
        )
        chk_mut = run_jar()
        if chk_mut == chk_orig:
            raise RuntimeError("Gradle incremental edit did not change checksum")

        # 3. Gradle local --build-cache clean restore
        reset_main()
        clean_builds()
        run_cmd(
            g_cmd(["assemble", "--no-daemon", "--offline", "--build-cache"]),
            cwd=proj, env=g_env,
        )
        clean_builds()
        _, _, g_cached, _ = run_cmd(
            g_cmd(["assemble", "--no-daemon", "--offline", "--build-cache"]),
            cwd=proj, env=g_env,
        )
        if run_jar() != chk_orig:
            raise RuntimeError("Gradle --build-cache restore checksum mismatch")

        # 4. FastCi DAG + CAS clean restore (skips JVM boot completely on hit)
        clean_builds()
        manifest = {
            "version": "1",
            "name": "gradle-dag",
            "cache_dir": os.path.join(work, "fastci-gradle-cas"),
            "jobs": [
                {
                    "id": "gradle-assemble",
                    "cmd": g_cmd(["assemble", "--no-daemon", "--offline", "--no-build-cache"]),
                    "inputs": [
                        "settings.gradle",
                        "core/build.gradle", "core/src",
                        "app/build.gradle", "app/src",
                    ],
                    "outputs": ["core/build/libs", "app/build/libs"],
                }
            ],
        }
        mpath = os.path.join(proj, "fastci.json")
        with open(mpath, "w", encoding="utf-8") as f:
            json.dump(manifest, f)

        rep_cold = os.path.join(work, "gradle_fci_cold.json")
        rep_warm = os.path.join(work, "gradle_fci_warm.json")
        _, _, fci_cold, _ = run_cmd(
            [fastci_bin, "run", "-f", mpath, "--report", rep_cold], cwd=proj, env=g_env
        )
        clean_builds()
        _, _, fci_proc_rest, _ = run_cmd(
            [fastci_bin, "run", "-f", mpath, "--report", rep_warm], cwd=proj, env=g_env
        )
        with open(rep_warm, "r", encoding="utf-8") as f:
            wrep = json.load(f)
        if wrep.get("jobs_cached", 0) != 1:
            raise RuntimeError("FastCi Gradle DAG restore did not hit cache")
        if run_jar() != chk_orig:
            raise RuntimeError("FastCi Gradle restored JAR checksum mismatch")

        return {
            "status": "ok",
            "modules": 2,
            "classes": 24,
            "gradle_version": gver,
            "baseline": {
                "cold_ms": round(g_cold, 2),
                "incremental_ms": round(g_inc, 2),
                "gradle_cache_restored_ms": round(g_cached, 2),
            },
            "fastci": {
                "cold_ms": round(fci_cold, 2),
                "cache_restored_ms": round(wrep["wall_ms"], 2),
                "cache_restored_proc_ms": round(fci_proc_rest, 2),
            },
        }
    except Exception as exc:
        return {"status": "skipped", "reason": str(exc)[:220]}
    finally:
        clean_dir(work)


def run_all_real_builds(fastci_bin, c_compiler=None, only=None, linker_launcher=None):
    results = {}
    selected = set(only or [])
    for name, fn in [
        ("cmake_ninja", lambda: bench_cmake_ninja(fastci_bin, c_compiler=c_compiler, linker_launcher=linker_launcher)),
        ("cargo", lambda: bench_cargo(fastci_bin)),
        ("gradle", lambda: bench_gradle(fastci_bin)),
    ]:
        if selected and name not in selected:
            continue
        try:
            results[name] = fn()
        except Exception as exc:
            sys.stderr.write(f"[real_builds] {name} failed: {exc}\n")
            results[name] = {"status": "error", "reason": str(exc)[:240]}
    return results


def main():
    ap = argparse.ArgumentParser(description="Run FastCi real-world comparative build benchmarks")
    ap.add_argument("--bin", required=True, help="Path to fastci binary")
    ap.add_argument("--cc", default=None, help="Explicit C compiler for CMake+Ninja workload")
    ap.add_argument("--linker", default=None, help="Optional linker launcher for the CMake workload")
    ap.add_argument("--only", default=None,
                    help="Comma-separated workloads (cmake_ninja,cargo,gradle)")
    ap.add_argument("--out", default=None, help="Optional JSON output path")
    args = ap.parse_args()

    only = [x.strip() for x in (args.only or "").split(",") if x.strip()]
    res = run_all_real_builds(os.path.abspath(args.bin), c_compiler=args.cc, only=only,
                              linker_launcher=args.linker)
    text = json.dumps(res, indent=2)
    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(text + "\n")
    print(text)


if __name__ == "__main__":
    main()
