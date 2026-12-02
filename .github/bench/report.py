#!/usr/bin/env python3
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
"""Benchmark merger, regression checker, and SVG/badge renderer (Python 3.8+, stdlib only).

Subcommands:
  report.py merge   IN_DIR --out result.json
  report.py stage   RESULT --out DIR [--history FILE] [--ancestors FILE]
  report.py publish RESULT --site DIR [--preview]

Styled after slibz's continuous benchmark site (GitHub Primer light/dark SVGs, Shields.io JSON
endpoint badges, history.json, latest.json, and bench-data dashboard README.md).
"""
import argparse
import glob
import html
import json
import os
import sys
import time

HISTORY_MAX = 500
TREND_RUNS = 40
FONT = "-apple-system,BlinkMacSystemFont,'Segoe UI','Noto Sans',Helvetica,Arial,sans-serif"

THEME = {
    "light": {
        "bg": "#ffffff", "card": "#f6f8fa", "fg": "#1f2328", "muted": "#59636e",
        "accent": "#0969da", "accent2": "#8250df", "win": "#1a7f37",
        "warn": "#9a6700", "loss": "#cf222e", "bar": "#afb8c1", "line": "#d1d9e0",
        "series": ["#0969da", "#1a7f37", "#8250df", "#bf3989", "#bc4c00", "#0e8a16"],
    },
    "dark": {
        "bg": "#0d1117", "card": "#151b23", "fg": "#f0f6fc", "muted": "#9198a1",
        "accent": "#4493f8", "accent2": "#ab7df8", "win": "#3fb950",
        "warn": "#d29922", "loss": "#f85149", "bar": "#656c76", "line": "#3d444d",
        "series": ["#4493f8", "#3fb950", "#ab7df8", "#f778ba", "#f0883e", "#56d364"],
    },
}

TARGET_ORDER = [
    "linux-x86_64-filc",
    "linux-aarch64-filc",
    "linux-x86_64-gcc",
    "linux-aarch64-gcc",
    "macos-arm64-clang",
    "windows-x64-msvc",
]

SHORT_LABEL = {
    "linux-x86_64-filc": "Linux x64 (Fil-C)",
    "linux-aarch64-filc": "Linux ARM64 (Fil-C)",
    "linux-x86_64-gcc": "Linux x64 (GCC)",
    "linux-aarch64-gcc": "Linux ARM64 (GCC)",
    "macos-arm64-clang": "macOS ARM64 (Clang)",
    "windows-x64-msvc": "Windows x64 (MSVC+MASM64)",
}


def fmt_times(r):
    if r >= 10:
        return f"{r:.0f}x"
    if r >= 1.5:
        return f"{r:.1f}x"
    return f"{r:.2f}x"


def ordered_targets(targets_dict):
    keys = [k for k in TARGET_ORDER if k in targets_dict]
    for k in sorted(targets_dict.keys()):
        if k not in keys:
            keys.append(k)
    return keys


def cmd_merge(args):
    files = sorted(glob.glob(os.path.join(args.in_dir, "**", "*.json"), recursive=True))
    targets = {}
    commit = ""
    subject = ""
    branch = ""
    run_url = ""
    timestamp = ""

    for fp in files:
        try:
            with open(fp, "r", encoding="utf-8") as f:
                d = json.load(f)
        except Exception:
            continue
        if not isinstance(d, dict) or "target" not in d or "micro" not in d:
            continue
        t = d["target"]
        targets[t] = {
            "label": d.get("label") or SHORT_LABEL.get(t, t),
            "toolchain": d.get("toolchain", ""),
            "system": d.get("system", {}),
            "micro": d.get("micro", {}),
            "pipeline": d.get("pipeline", {}),
            "repo_deps": d.get("repo_deps"),
            "real_builds": d.get("real_builds"),
        }
        commit = commit or d.get("commit", "")
        subject = subject or d.get("subject", "")
        branch = branch or d.get("branch", "")
        run_url = run_url or d.get("run_url", "")
        timestamp = max(timestamp, d.get("timestamp", ""))

    if not targets:
        sys.stderr.write(f"No valid benchmark JSON files found in {args.in_dir}\n")
        sys.exit(1)

    merged = {
        "schema_version": 1,
        "timestamp": timestamp or time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "commit": commit or os.environ.get("GITHUB_SHA", ""),
        "subject": subject,
        "branch": branch,
        "run_url": run_url,
        "targets": {k: targets[k] for k in ordered_targets(targets)},
    }
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(merged, f, indent=2)
    print(f"Merged {len(targets)} targets into {args.out}")


def find_baseline(history, ancestors):
    if not history:
        return None
    if ancestors:
        by_sha = {e.get("commit"): e for e in history if e.get("commit")}
        for sha in ancestors:
            if sha in by_sha:
                return by_sha[sha]
    return history[-1]


def build_summary_md(result, baseline):
    lines = []
    sha = (result.get("commit") or "")[:7]
    lines.append(f"## FastCi Continuous Benchmarks (`{sha}`)")
    lines.append("")
    lines.append(
        "| Target | Runtime / ASM | CRC32C HW (vs C) | `find_byte` ASM (vs C) | "
        "BLAKE3-4x ASM (vs 1x) | `slibz` unpack | Statcache Cold -> Hot | "
        "12-Job DAG Cold -> Warm | Billed Weight | Peak RSS |"
    )
    lines.append("|---|---|---:|---:|---:|---:|---:|---:|---:|---:|")

    warnings = []
    targets = result.get("targets", {})
    base_targets = (baseline or {}).get("targets", {})

    for tid in ordered_targets(targets):
        t = targets[tid]
        m = t.get("micro", {})
        p = t.get("pipeline", {})
        label = SHORT_LABEL.get(tid, t.get("label", tid))
        runtime = "Fil-C SaRCAsm" if m.get("filc") else ("ASM" if m.get("asm_kernels") else "C11")

        crc_hw = float(m.get("crc32c_hw_mbps", 0))
        crc_c = float(m.get("crc32c_c_mbps", 1))
        fb_a = float(m.get("find_byte_asm_mbps", 0))
        fb_c = float(m.get("find_byte_c_mbps", 1))
        b3 = float(m.get("blake3_asm_mbps", 0))
        b3_4x = float(m.get("blake3_4x_asm_mbps", 0))
        b3_col = (
            f"**{b3_4x:,.0f}** ({fmt_times(b3_4x / max(b3, 0.1))}) MB/s"
            if b3_4x > 0
            else f"{b3:,.0f} MB/s"
        )
        slz_u = float(m.get("slz_unpack_mbps", 0))
        sc_cold = float(m.get("statcache_cold_us", 0))
        sc_hot = float(m.get("statcache_hot_us", 0))
        sc_x = (sc_cold / sc_hot) if sc_hot > 0 else 0.0

        cold_ms = float(p.get("cold_wall_ms", 0))
        warm_ms = float(p.get("warm_wall_ms", 0))
        sp = float(p.get("speedup", 1))
        mult = float(p.get("runner_cost_multiplier", 1))
        rss_mb = float(p.get("warm_rss_kb", m.get("peak_rss_kb", 0))) / 1024.0

        lines.append(
            f"| **{label}** | {runtime} "
            f"| **{crc_hw:,.0f}** ({fmt_times(crc_hw / max(crc_c, 0.1))}) "
            f"| **{fb_a:,.0f}** ({fmt_times(fb_a / max(fb_c, 0.1))}) "
            f"| {b3_col} | {slz_u:,.0f} MB/s "
            f"| {sc_cold:.1f} -> **{sc_hot:.1f} us** ({fmt_times(sc_x)}) "
            f"| {cold_ms:.1f} -> **{warm_ms:.1f} ms** (**{fmt_times(sp)}**) "
            f"| {mult:.0f}x | {rss_mb:.1f} MiB |"
        )

        if tid in base_targets:
            bm = base_targets[tid].get("micro", {})
            bp = base_targets[tid].get("pipeline", {})
            b_crc_ratio = float(bm.get("crc32c_hw_mbps", 0)) / max(float(bm.get("crc32c_c_mbps", 1)), 0.1)
            c_crc_ratio = crc_hw / max(crc_c, 0.1)
            if b_crc_ratio > 0 and (c_crc_ratio - b_crc_ratio) / b_crc_ratio < -0.20:
                warnings.append(
                    f"{label}: CRC32C HW/C ratio shifted {b_crc_ratio:.1f}x -> {c_crc_ratio:.1f}x"
                )
            b_warm = float(bp.get("warm_wall_ms", 0))
            if b_warm > 2.0 and warm_ms > b_warm * 1.35:
                warnings.append(
                    f"{label}: 12-job warm DAG shifted {b_warm:.1f}ms -> {warm_ms:.1f}ms"
                )

    lines.append("")
    if warnings:
        lines.append("### Noise / Drift Notices (non-failing)")
        for w in warnings:
            lines.append(f"- {w}")
            print(f"::warning::FastCi bench drift: {w}")
        lines.append("")

    if "windows-x64-msvc" in targets:
        wt = targets["windows-x64-msvc"]
        wm = wt["micro"]
        wp = wt["pipeline"]
        saved_billed = float(wp.get("cold_billed_ms", 0)) - float(wp.get("warm_billed_ms", 0))
        lines.append(
            f"> **Windows Cost Reduction (2x runner billing):** MASM64 hardware CRC32C "
            f"**{wm.get('crc32c_hw_mbps', 0):,.0f} MB/s**, SSE2 `find_byte` "
            f"**{wm.get('find_byte_asm_mbps', 0):,.0f} MB/s**, statcache "
            f"**{wm.get('statcache_cold_us', 0):.1f} -> {wm.get('statcache_hot_us', 0):.1f} us/file**, "
            f"and CAS hardlink/move restore cut the 12-job DAG from **{wp.get('cold_wall_ms', 0):.1f} ms** "
            f"to **{wp.get('warm_wall_ms', 0):.1f} ms** (**{wp.get('speedup', 1):.1f}x faster**, "
            f"saving **{saved_billed:.1f} billed ms** per run)."
        )
        lines.append("")

    # Real-world comparative build benchmarks table (CMake+Ninja, Cargo, Gradle)
    rb_rows = []
    for tid in ordered_targets(targets):
        t = targets[tid]
        rb = t.get("real_builds")
        if not isinstance(rb, dict):
            continue
        label = SHORT_LABEL.get(tid, t.get("label", tid))

        cm = rb.get("cmake_ninja") or {}
        if cm.get("status") == "ok":
            b = cm["baseline"]
            fci = cm["fastci"]
            cc = cm.get("ccache") or {}
            sc = cm.get("sccache") or {}
            cc_str = (
                f"{cc['cache_restored_ms']:.0f} ms"
                if cc.get("status") == "ok"
                else "n/a"
            )
            sc_str = (
                f"{sc['cache_restored_ms']:.0f} ms"
                if sc.get("status") == "ok"
                else "n/a"
            )
            sp_wrap = b["clean_rebuild_ms"] / max(fci["cache_restored_ms"], 0.1)
            sp_dag = b["clean_rebuild_ms"] / max(fci["dag_restore_ms"], 0.1)
            rb_rows.append(
                f"| **{label}** | CMake + Ninja (32 TUs) "
                f"| {b['cold_ms']:.0f} ms | {b['incremental_ms']:.0f} ms "
                f"| {b['clean_rebuild_ms']:.0f} ms | `ccache`: {cc_str} · `sccache`: {sc_str} "
                f"| **{fci['cache_restored_ms']:.0f} ms** ({fmt_times(sp_wrap)}) "
                f"| **{fci['dag_restore_ms']:.1f} ms** ({fmt_times(sp_dag)}) |"
            )

        cg = rb.get("cargo") or {}
        if cg.get("status") == "ok":
            b = cg["baseline"]
            fci = cg["fastci"]
            sc = cg.get("sccache") or {}
            sc_str = (
                f"{sc['cache_restored_ms']:.0f} ms"
                if sc.get("status") == "ok"
                else "n/a"
            )
            sp_wrap = b["clean_rebuild_ms"] / max(fci["cache_restored_ms"], 0.1)
            sp_dag = b["clean_rebuild_ms"] / max(fci["dag_restore_ms"], 0.1)
            rb_rows.append(
                f"| **{label}** | Cargo (3 crates) "
                f"| {b['cold_ms']:.0f} ms | {b['incremental_ms']:.0f} ms "
                f"| {b['clean_rebuild_ms']:.0f} ms | `sccache`: {sc_str} "
                f"| **{fci['cache_restored_ms']:.0f} ms** ({fmt_times(sp_wrap)}) "
                f"| **{fci['dag_restore_ms']:.1f} ms** ({fmt_times(sp_dag)}) |"
            )

        gr = rb.get("gradle") or {}
        if gr.get("status") == "ok":
            b = gr["baseline"]
            fci = gr["fastci"]
            sp_dag = b["cold_ms"] / max(fci["cache_restored_ms"], 0.1)
            rb_rows.append(
                f"| **{label}** | Java / Gradle (24 classes) "
                f"| {b['cold_ms']:.0f} ms | {b['incremental_ms']:.0f} ms "
                f"| {b['cold_ms']:.0f} ms | Gradle `--build-cache`: {b['gradle_cache_restored_ms']:.0f} ms "
                f"| — | **{fci['cache_restored_ms']:.1f} ms** ({fmt_times(sp_dag)}) |"
            )

    if rb_rows:
        lines.append("### Real-World Comparative Build Benchmarks (Cold · Incremental · Cache-Restored)")
        lines.append("")
        lines.append(
            "| Target | Workload | Cold | Incremental | Clean Rebuild (no cache) | "
            "Comparator Cache Restore | FastCi Wrapper Restore | FastCi DAG CAS Restore |"
        )
        lines.append("|---|---|---:|---:|---:|---:|---:|---:|")
        lines.extend(rb_rows)
        lines.append("")
        lines.append(
            "_FastCi wrapper restore also caches the link step on the native Linux GCC benchmarks; "
            "ccache and sccache are compiler-only (ccache explicitly does not "
            "support linking). Windows uses MSVC link.exe, which FastCi currently "
            "passes through._"
        )
        lines.append("")

    return "\n".join(lines)


def cmd_stage(args):
    with open(args.result, "r", encoding="utf-8") as f:
        res = json.load(f)
    history = []
    if args.history and os.path.exists(args.history):
        try:
            with open(args.history, "r", encoding="utf-8") as f:
                history = json.load(f)
        except Exception:
            history = []
    ancestors = []
    if args.ancestors and os.path.exists(args.ancestors):
        with open(args.ancestors, "r", encoding="utf-8") as f:
            ancestors = [ln.strip() for ln in f if ln.strip()]
    base = find_baseline(history, ancestors)
    md = build_summary_md(res, base)
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "summary.md"), "w", encoding="utf-8") as f:
        f.write(md)
    print(f"Wrote {os.path.join(args.out, 'summary.md')}")


def esc(s):
    return html.escape(str(s), quote=True)


def render_hero_svg(result, mode):
    c = THEME[mode]
    W, H = 960, 440
    targets = result.get("targets", {})
    tids = ordered_targets(targets)
    sha = (result.get("commit") or "")[:7]
    date = (result.get("timestamp") or "")[:10]

    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img">',
        f'<title>FastCi Continuous Cross-Platform Benchmarks ({esc(sha)})</title>',
        f'<rect width="{W}" height="{H}" rx="12" fill="{c["bg"]}" stroke="{c["line"]}" stroke-width="1"/>',
        f'<text x="24" y="34" font-family="{FONT}" font-size="18" font-weight="700" fill="{c["fg"]}">FastCi Continuous Benchmarks</text>',
        f'<text x="24" y="54" font-family="{FONT}" font-size="12" fill="{c["muted"]}">C11 + Assembly (Fil-C SaRCAsm &amp; Native MASM64/ELF/Mach-O) · commit {esc(sha)} · {esc(date)} · GitHub-hosted runners</text>',
        f'<line x1="24" y1="68" x2="{W - 24}" y2="68" stroke="{c["line"]}" stroke-width="1"/>',
    ]

    lx, ly, lw, lh = 24, 82, 446, 334
    out.append(f'<rect x="{lx}" y="{ly}" width="{lw}" height="{lh}" rx="8" fill="{c["card"]}" stroke="{c["line"]}" stroke-width="1"/>')
    out.append(f'<text x="{lx + 16}" y="{ly + 26}" font-family="{FONT}" font-size="14" font-weight="600" fill="{c["fg"]}">12-Job DAG Pipeline: Cold vs Warm CAS (lower is faster)</text>')
    out.append(f'<text x="{lx + 16}" y="{ly + 43}" font-family="{FONT}" font-size="11" fill="{c["muted"]}">Gray = Cold build · Blue = Warm CAS + statcache restore</text>')

    max_ms = max(
        [float(targets[k].get("pipeline", {}).get("cold_wall_ms", 1.0)) for k in tids] or [1.0]
    )
    bar_x = lx + 16
    bar_max_w = lw - 120
    row_y = ly + 64
    row_h = 43

    for tid in tids[:6]:
        t = targets[tid]
        p = t.get("pipeline", {})
        lbl = SHORT_LABEL.get(tid, t.get("label", tid))
        cold_ms = float(p.get("cold_wall_ms", 0))
        warm_ms = float(p.get("warm_wall_ms", 0))
        sp = float(p.get("speedup", 1.0))
        rss_mb = float(p.get("warm_rss_kb", 0)) / 1024.0

        cw = max(4.0, (cold_ms / max_ms) * bar_max_w)
        ww = max(4.0, (warm_ms / max_ms) * bar_max_w)

        out.append(f'<text x="{bar_x}" y="{row_y}" font-family="{FONT}" font-size="11.5" font-weight="600" fill="{c["fg"]}">{esc(lbl)}</text>')
        out.append(f'<text x="{lx + lw - 16}" y="{row_y}" text-anchor="end" font-family="{FONT}" font-size="11" font-weight="600" fill="{c["win"]}">{esc(fmt_times(sp))} faster · {rss_mb:.1f} MiB</text>')
        out.append(f'<rect x="{bar_x}" y="{row_y + 6}" width="{cw:.1f}" height="8" rx="3" fill="{c["bar"]}" opacity="0.75"/>')
        out.append(f'<text x="{bar_x + cw + 6:.1f}" y="{row_y + 13}" font-family="{FONT}" font-size="10" fill="{c["muted"]}">{cold_ms:.1f} ms</text>')
        out.append(f'<rect x="{bar_x}" y="{row_y + 17}" width="{ww:.1f}" height="9" rx="3" fill="{c["accent"]}"/>')
        out.append(f'<text x="{bar_x + ww + 6:.1f}" y="{row_y + 25}" font-family="{FONT}" font-size="10.5" font-weight="600" fill="{c["fg"]}">{warm_ms:.1f} ms</text>')
        row_y += row_h

    rx, ry, rw, rh = 490, 82, 446, 334
    out.append(f'<rect x="{rx}" y="{ry}" width="{rw}" height="{rh}" rx="8" fill="{c["card"]}" stroke="{c["line"]}" stroke-width="1"/>')
    out.append(f'<text x="{rx + 16}" y="{ry + 26}" font-family="{FONT}" font-size="14" font-weight="600" fill="{c["fg"]}">Hardware ASM Kernels (MB/s, higher is faster)</text>')
    out.append(f'<text x="{rx + 16}" y="{ry + 43}" font-family="{FONT}" font-size="11" fill="{c["muted"]}">Blue = CRC32C HW · Purple = SIMD find_byte · vs portable C11</text>')

    max_mbps = max(
        [max(float(targets[k].get("micro", {}).get("crc32c_hw_mbps", 1.0)),
             float(targets[k].get("micro", {}).get("find_byte_asm_mbps", 1.0))) for k in tids] or [1.0]
    )
    rbar_x = rx + 16
    rbar_max_w = rw - 130
    row_y = ry + 64

    for tid in tids[:6]:
        t = targets[tid]
        m = t.get("micro", {})
        lbl = SHORT_LABEL.get(tid, t.get("label", tid))
        crc_hw = float(m.get("crc32c_hw_mbps", 0))
        crc_c = float(m.get("crc32c_c_mbps", 1))
        fb_a = float(m.get("find_byte_asm_mbps", 0))
        sc_c = float(m.get("statcache_cold_us", 0))
        sc_h = float(m.get("statcache_hot_us", 1))
        sc_x = (sc_c / sc_h) if sc_h > 0 else 1.0

        w1 = max(4.0, (crc_hw / max_mbps) * rbar_max_w)
        w2 = max(4.0, (fb_a / max_mbps) * rbar_max_w)

        out.append(f'<text x="{rbar_x}" y="{row_y}" font-family="{FONT}" font-size="11.5" font-weight="600" fill="{c["fg"]}">{esc(lbl)}</text>')
        out.append(f'<text x="{rx + rw - 16}" y="{row_y}" text-anchor="end" font-family="{FONT}" font-size="10.5" fill="{c["muted"]}">CRC {esc(fmt_times(crc_hw / max(crc_c, 0.1)))} · sc {esc(fmt_times(sc_x))}</text>')
        out.append(f'<rect x="{rbar_x}" y="{row_y + 6}" width="{w1:.1f}" height="8" rx="3" fill="{c["accent"]}"/>')
        out.append(f'<text x="{rbar_x + w1 + 6:.1f}" y="{row_y + 13}" font-family="{FONT}" font-size="10" fill="{c["fg"]}">{crc_hw:,.0f} MB/s</text>')
        out.append(f'<rect x="{rbar_x}" y="{row_y + 17}" width="{w2:.1f}" height="8" rx="3" fill="{c["accent2"]}"/>')
        out.append(f'<text x="{rbar_x + w2 + 6:.1f}" y="{row_y + 24}" font-family="{FONT}" font-size="10" fill="{c["fg"]}">{fb_a:,.0f} MB/s</text>')
        row_y += row_h

    out.append("</svg>")
    return "\n".join(out)


def render_trend_svg(history, mode):
    c = THEME[mode]
    W, H = 960, 290
    recent = history[-TREND_RUNS:]

    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img">',
        f'<title>FastCi Benchmark History over last {len(recent)} main runs</title>',
        f'<rect width="{W}" height="{H}" rx="12" fill="{c["bg"]}" stroke="{c["line"]}" stroke-width="1"/>',
        f'<text x="24" y="32" font-family="{FONT}" font-size="16" font-weight="700" fill="{c["fg"]}">Trend across main commits (last {len(recent)} run{"s" if len(recent) != 1 else ""})</text>',
    ]

    panels = [
        (24, 52, 444, 190, "Warm 12-Job DAG Latency (ms, lower is better)", "pipeline", "warm_wall_ms"),
        (492, 52, 444, 190, "CRC32C HW Kernel Throughput (MB/s, higher is better)", "micro", "crc32c_hw_mbps"),
    ]

    tracked = [
        ("linux-x86_64-filc", "Linux Fil-C"),
        ("linux-x86_64-gcc", "Linux GCC"),
        ("macos-arm64-clang", "macOS ARM64"),
        ("windows-x64-msvc", "Windows MASM64"),
    ]

    for px, py, pw, ph, title, sec, field in panels:
        out.append(f'<rect x="{px}" y="{py}" width="{pw}" height="{ph}" rx="8" fill="{c["card"]}" stroke="{c["line"]}" stroke-width="1"/>')
        out.append(f'<text x="{px + 14}" y="{py + 22}" font-family="{FONT}" font-size="12.5" font-weight="600" fill="{c["fg"]}">{esc(title)}</text>')

        gx, gy, gw, gh = px + 52, py + 36, pw - 68, ph - 54
        vals = []
        for entry in recent:
            for tid, _ in tracked:
                v = entry.get("targets", {}).get(tid, {}).get(sec, {}).get(field)
                if isinstance(v, (int, float)) and v > 0:
                    vals.append(float(v))
        ymax = max(vals) * 1.15 if vals else 10.0

        for step in (0.0, 0.5, 1.0):
            yy = gy + gh - step * gh
            yv = ymax * step
            lbl = f"{yv:,.0f}" if yv >= 100 else f"{yv:.1f}"
            out.append(f'<line x1="{gx}" y1="{yy:.1f}" x2="{gx + gw}" y2="{yy:.1f}" stroke="{c["line"]}" stroke-width="1" stroke-dasharray="3,3"/>')
            out.append(f'<text x="{gx - 6}" y="{yy + 3:.1f}" text-anchor="end" font-family="{FONT}" font-size="9.5" fill="{c["muted"]}">{esc(lbl)}</text>')

        n = len(recent)
        for idx, (tid, _) in enumerate(tracked):
            col = c["series"][idx % len(c["series"])]
            pts = []
            for i, entry in enumerate(recent):
                v = entry.get("targets", {}).get(tid, {}).get(sec, {}).get(field)
                if isinstance(v, (int, float)) and v > 0:
                    x = gx + (gw * 0.5 if n == 1 else (i / (n - 1)) * gw)
                    y = gy + gh - (float(v) / ymax) * gh
                    pts.append((x, y))
            if len(pts) >= 2:
                d = " ".join(f"{x:.1f},{y:.1f}" for x, y in pts)
                out.append(f'<polyline fill="none" stroke="{col}" stroke-width="2.2" points="{d}"/>')
            for x, y in pts:
                out.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="3.2" fill="{col}"/>')

    lx = 28
    ly = H - 20
    for idx, (_, name) in enumerate(tracked):
        col = c["series"][idx % len(c["series"])]
        out.append(f'<rect x="{lx}" y="{ly - 9}" width="12" height="12" rx="3" fill="{col}"/>')
        out.append(f'<text x="{lx + 18}" y="{ly + 1}" font-family="{FONT}" font-size="11.5" fill="{c["fg"]}">{esc(name)}</text>')
        lx += 145

    out.append("</svg>")
    return "\n".join(out)


def render_real_builds_svg(result, mode):
    """Render comparative real-world build benchmark SVG (CMake+Ninja, Cargo, Java/Gradle)."""
    c = THEME[mode]
    W, H = 960, 440
    targets = result.get("targets", {})
    tids = ordered_targets(targets)
    sha = (result.get("commit") or "")[:7]
    date = (result.get("timestamp") or "")[:10]

    # Pick representative targets that have real_builds data (prefer Linux x64, Windows x64, macOS ARM64, Fil-C)
    pref = [
        "linux-x86_64-gcc",
        "windows-x64-msvc",
        "macos-arm64-clang",
        "linux-x86_64-filc",
        "linux-aarch64-gcc",
        "linux-aarch64-filc",
    ]
    ordered = [t for t in pref if t in targets and isinstance(targets[t].get("real_builds"), dict)]
    for t in tids:
        if t not in ordered and isinstance(targets[t].get("real_builds"), dict):
            ordered.append(t)

    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img">',
        f'<title>FastCi Real-World Comparative Build Benchmarks ({esc(sha)})</title>',
        f'<rect width="{W}" height="{H}" rx="12" fill="{c["bg"]}" stroke="{c["line"]}" stroke-width="1"/>',
        f'<text x="24" y="34" font-family="{FONT}" font-size="18" font-weight="700" fill="{c["fg"]}">Real-World Build Benchmarks: Cold vs Incremental vs Cache-Restored</text>',
        f'<text x="24" y="54" font-family="{FONT}" font-size="12" fill="{c["muted"]}">CMake+Ninja vs ccache/sccache/FastCi (cc+link) · Cargo vs sccache/FastCi · Gradle vs FastCi · commit {esc(sha)} · {esc(date)} (lower ms is faster)</text>',
        f'<line x1="24" y1="68" x2="{W - 24}" y2="68" stroke="{c["line"]}" stroke-width="1"/>',
    ]

    cards = [
        ("cmake_ninja", "CMake + Ninja (32 C11 TUs)", "ccache", 24, 82, 294, 334),
        ("cargo",       "Cargo (3-crate Rust WS)",    "sccache", 333, 82, 294, 334),
        ("gradle",      "Java / Gradle (24 classes)", "gradle_cache", 642, 82, 294, 334),
    ]

    for key, title, comp_key, cx, cy, cw, ch in cards:
        out.append(f'<rect x="{cx}" y="{cy}" width="{cw}" height="{ch}" rx="8" fill="{c["card"]}" stroke="{c["line"]}" stroke-width="1"/>')
        out.append(f'<text x="{cx + 14}" y="{cy + 24}" font-family="{FONT}" font-size="13.5" font-weight="600" fill="{c["fg"]}">{esc(title)}</text>')

        entries = []
        for tid in ordered:
            rb = (targets[tid].get("real_builds") or {}).get(key) or {}
            if rb.get("status") == "ok":
                entries.append((tid, rb))
        entries = entries[:4]

        if not entries:
            out.append(f'<text x="{cx + 14}" y="{cy + 60}" font-family="{FONT}" font-size="11.5" fill="{c["muted"]}">No runners reported this workload yet.</text>')
            continue

        max_ms = 1.0
        for _, rb in entries:
            b = rb["baseline"]
            max_ms = max(max_ms, float(b.get("cold_ms", 1.0)), float(b.get("clean_rebuild_ms", 1.0)))
            fci = rb.get("fastci") or {}
            for v in (fci.get("cache_restored_ms"), fci.get("dag_restore_ms")):
                if v is not None:
                    max_ms = max(max_ms, float(v))
            for ck in ("ccache", "sccache"):
                co = rb.get(ck) or {}
                if co.get("status") == "ok":
                    max_ms = max(max_ms, float(co.get("cache_restored_ms", 1.0)))

        legend = (
            "Gray Cold · Amber ccache · Purple sccache · Blue FastCi cc+link · Green DAG"
            if key == "cmake_ninja"
            else ("Gray Cold · Amber sccache · Blue FastCi · Green DAG"
                  if key == "cargo"
                  else "Gray Cold · Amber Gradle cache · Green FastCi DAG")
        )
        out.append(f'<text x="{cx + 14}" y="{cy + 40}" font-family="{FONT}" font-size="8.5" fill="{c["muted"]}">{esc(legend)}</text>')

        bx = cx + 14
        bmax = cw - 86
        ry = cy + 60
        row_step = 66

        for tid, rb in entries:
            lbl = SHORT_LABEL.get(tid, tid)
            b = rb["baseline"]
            fci = rb["fastci"]
            cold_ms = float(b.get("clean_rebuild_ms", b.get("cold_ms", 1.0)))
            if key == "gradle":
                comp_ms = float(b.get("gradle_cache_restored_ms", 0))
                comp_lbl = "Gradle"
                wrap_ms = None
                dag_ms = float(fci.get("cache_restored_ms", 1.0))
                comparators = [(comp_lbl, comp_ms, c["warn"])] if comp_ms > 0 else []
            else:
                comparators = []
                if key == "cmake_ninja":
                    for ck, col in (("ccache", c["warn"]), ("sccache", c["accent2"])):
                        co = rb.get(ck) or {}
                        if co.get("status") == "ok":
                            comparators.append(
                                (ck, float(co["cache_restored_ms"]), col)
                            )
                else:
                    co = rb.get(comp_key) or {}
                    if co.get("status") == "ok":
                        comparators.append(
                            (comp_key, float(co["cache_restored_ms"]), c["warn"])
                        )
                wrap_ms = float(fci.get("cache_restored_ms", 1.0))
                dag_ms = float(fci.get("dag_restore_ms", 1.0))

            sp = cold_ms / max(dag_ms if wrap_ms is None else wrap_ms, 0.1)
            out.append(f'<text x="{bx}" y="{ry}" font-family="{FONT}" font-size="11" font-weight="600" fill="{c["fg"]}">{esc(lbl)}</text>')
            out.append(f'<text x="{cx + cw - 12}" y="{ry}" text-anchor="end" font-family="{FONT}" font-size="10.5" font-weight="600" fill="{c["win"]}">{esc(fmt_times(sp))} faster</text>')

            bars = [("Cold", cold_ms, c["bar"])]
            bars.extend(comparators)
            if wrap_ms is not None:
                bars.append(("FastCi", wrap_ms, c["accent"]))
            bars.append(("DAG", dag_ms, c["win"]))

            by = ry + 6
            bh = 9 if len(bars) <= 3 else 7
            gap = 3 if len(bars) <= 3 else 2
            for blbl, bval, bcol in bars:
                bw = max(3.0, (bval / max_ms) * bmax)
                out.append(f'<rect x="{bx}" y="{by}" width="{bw:.1f}" height="{bh}" rx="2.5" fill="{bcol}"/>')
                val_txt = f"{bval:.1f}ms" if bval < 100 else f"{bval:.0f}ms"
                out.append(f'<text x="{bx + bw + 5:.1f}" y="{by + bh - 1}" font-family="{FONT}" font-size="9" fill="{c["fg"]}">{esc(blbl)} {val_txt}</text>')
                by += bh + gap

            ry += row_step

    out.append("</svg>")
    return "\n".join(out)


def write_badge(path, label, message, color="brightgreen"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    data = {"schemaVersion": 1, "label": label, "message": message, "color": color}
    with open(path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)


def cmd_publish(args):
    with open(args.result, "r", encoding="utf-8") as f:
        res = json.load(f)

    site = args.site
    os.makedirs(site, exist_ok=True)
    hist_path = os.path.join(site, "history.json")
    history = []
    if os.path.exists(hist_path):
        try:
            with open(hist_path, "r", encoding="utf-8") as f:
                history = json.load(f)
        except Exception:
            history = []

    sha = res.get("commit", "")
    history = [e for e in history if not (sha and e.get("commit") == sha)]
    history.append(res)
    if len(history) > HISTORY_MAX:
        history = history[-HISTORY_MAX:]

    newest = res if args.preview else history[-1]

    with open(hist_path, "w", encoding="utf-8") as f:
        json.dump(history, f, indent=2)
    with open(os.path.join(site, "latest.json"), "w", encoding="utf-8") as f:
        json.dump(newest, f, indent=2)

    svg_dir = os.path.join(site, "svg")
    os.makedirs(svg_dir, exist_ok=True)
    for mode in ("light", "dark"):
        with open(os.path.join(svg_dir, f"hero-{mode}.svg"), "w", encoding="utf-8") as f:
            f.write(render_hero_svg(newest, mode))
        with open(os.path.join(svg_dir, f"trend-{mode}.svg"), "w", encoding="utf-8") as f:
            f.write(render_trend_svg(history, mode))
        with open(os.path.join(svg_dir, f"real-builds-{mode}.svg"), "w", encoding="utf-8") as f:
            f.write(render_real_builds_svg(newest, mode))

    bdir = os.path.join(site, "badges")
    targets = newest.get("targets", {})

    if "linux-x86_64-filc" in targets:
        t = targets["linux-x86_64-filc"]
        p = t["pipeline"]
        m = t["micro"]
        write_badge(
            os.path.join(bdir, "filc-dag.json"),
            "Fil-C 12-job DAG",
            f"{p['warm_wall_ms']:.1f} ms ({fmt_times(p['speedup'])} vs cold)",
            "brightgreen",
        )
        write_badge(
            os.path.join(bdir, "crc32c.json"),
            "CRC32C HW (Fil-C)",
            f"{m['crc32c_hw_mbps']:,.0f} MB/s",
            "blue",
        )
        write_badge(
            os.path.join(bdir, "find-byte.json"),
            "find_byte SIMD",
            f"{m['find_byte_asm_mbps']:,.0f} MB/s",
            "blueviolet",
        )

    if "windows-x64-msvc" in targets:
        wt = targets["windows-x64-msvc"]
        wp = wt["pipeline"]
        wm = wt["micro"]
        write_badge(
            os.path.join(bdir, "windows-dag.json"),
            "Windows MASM64 DAG",
            f"{wp['warm_wall_ms']:.1f} ms ({fmt_times(wp['speedup'])} vs cold)",
            "brightgreen",
        )
        sc_x = float(wm.get("statcache_cold_us", 0)) / max(float(wm.get("statcache_hot_us", 1)), 0.01)
        write_badge(
            os.path.join(bdir, "windows-statcache.json"),
            "Windows statcache",
            f"{wm.get('statcache_hot_us', 0):.1f} us/file ({fmt_times(sc_x)})",
            "informational",
        )

    if "linux-x86_64-gcc" in targets:
        gp = targets["linux-x86_64-gcc"]["pipeline"]
        rss_mb = float(gp.get("warm_rss_kb", 0)) / 1024.0
        write_badge(
            os.path.join(bdir, "rss.json"),
            "Peak RSS",
            f"{rss_mb:.1f} MiB",
            "success",
        )
        rb = targets["linux-x86_64-gcc"].get("real_builds") or {}
        cm = rb.get("cmake_ninja") or {}
        if cm.get("status") == "ok":
            sp = cm["baseline"]["clean_rebuild_ms"] / max(cm["fastci"]["cache_restored_ms"], 0.1)
            write_badge(
                os.path.join(bdir, "cmake-fastci.json"),
                "CMake+Ninja restore",
                f"{cm['fastci']['cache_restored_ms']:.0f} ms ({fmt_times(sp)} vs clean)",
                "brightgreen",
            )
        cg = rb.get("cargo") or {}
        if cg.get("status") == "ok":
            sp = cg["baseline"]["clean_rebuild_ms"] / max(cg["fastci"]["cache_restored_ms"], 0.1)
            write_badge(
                os.path.join(bdir, "cargo-fastci.json"),
                "Cargo restore",
                f"{cg['fastci']['cache_restored_ms']:.0f} ms ({fmt_times(sp)} vs clean)",
                "brightgreen",
            )
        gr = rb.get("gradle") or {}
        if gr.get("status") == "ok":
            sp = gr["baseline"]["cold_ms"] / max(gr["fastci"]["cache_restored_ms"], 0.1)
            write_badge(
                os.path.join(bdir, "gradle-fastci.json"),
                "Gradle DAG restore",
                f"{gr['fastci']['cache_restored_ms']:.1f} ms ({fmt_times(sp)} vs cold)",
                "brightgreen",
            )

    base = history[-2] if len(history) >= 2 else None
    dash = [
        "# FastCi Benchmark Data (`bench-data`)",
        "",
        "Automatically published from `main` by `.github/workflows/bench.yml`. "
        "No bot commits touch `main`.",
        "",
        "![FastCi Benchmarks](svg/hero-light.svg)",
        "",
        "![FastCi Real-World Build Benchmarks](svg/real-builds-light.svg)",
        "",
        "![FastCi Trends](svg/trend-light.svg)",
        "",
        build_summary_md(newest, base),
        f"Total archived runs in [`history.json`](history.json): **{len(history)}**.",
        "",
    ]
    with open(os.path.join(site, "README.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(dash))
    print(f"Published site to {site} ({len(history)} runs in history)")


def main():
    ap = argparse.ArgumentParser(description="FastCi benchmark report & site publisher")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_m = sub.add_parser("merge")
    p_m.add_argument("in_dir")
    p_m.add_argument("--out", required=True)

    p_s = sub.add_parser("stage")
    p_s.add_argument("result")
    p_s.add_argument("--out", required=True)
    p_s.add_argument("--history", default="")
    p_s.add_argument("--ancestors", default="")

    p_p = sub.add_parser("publish")
    p_p.add_argument("result")
    p_p.add_argument("--site", required=True)
    p_p.add_argument("--preview", action="store_true")

    args = ap.parse_args()
    if args.cmd == "merge":
        cmd_merge(args)
    elif args.cmd == "stage":
        cmd_stage(args)
    elif args.cmd == "publish":
        cmd_publish(args)


if __name__ == "__main__":
    main()
