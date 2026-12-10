#!/usr/bin/env python3
"""Summary of the M4 runs: full-length comparison (SPEC on flat, server traces on mlpm) and the short tuning runs.

Full length: IPC of every policy relative to base (hawkeye_cost with the code fix) and to plain Hawkeye; geomeans.
SPEC lru / hawkeye come from results/m1/flat_w50000000_s200000000 (same binaries' behaviour, same configuration).
Short runs: each variant vs base, and each cost variant vs its random-baseline twin (<variant>r).
Writes results/m4/SUMMARY.md and prints it.
"""
import glob
import math
import os
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
M4 = ROOT / "results" / "m4"


def load(directory):
    runs = {}
    for f in glob.glob(str(directory / "*.txt")):
        m = re.search(r"CPU 0 cumulative IPC: ([\d.]+)", Path(f).read_text(errors="replace"))
        if not m:
            continue
        trace, variant = os.path.basename(f)[:-4].rsplit(".", 1)
        runs.setdefault(trace, {})[variant] = float(m.group(1))
    return runs


def pct(a, b):
    return 100.0 * (a / b - 1.0)


def geomean_pct(ratios):
    return 100.0 * (math.exp(sum(math.log(r) for r in ratios) / len(ratios)) - 1.0) if ratios else float("nan")


def full_table(runs, title, variants):
    lines = [f"### {title}", "", "IPC change vs base (Hawkeye + code fix), %. Last columns: base vs plain Hawkeye, lean − leanr.", ""]
    lines.append("| Trace | " + " | ".join(variants) + " | base vs Hawkeye | lean − leanr |")
    lines.append("|---|" + "---:|" * (len(variants) + 2))
    ratios = {v: [] for v in variants}
    base_vs_hk, cost_specific = [], []
    for t in sorted(runs):
        r = runs[t]
        b = r.get("base")
        if b is None:
            continue
        cells = []
        for v in variants:
            if v in r:
                cells.append(f"{pct(r[v], b):+.1f}")
                ratios[v].append(r[v] / b)
            else:
                cells.append("–")
        bh = f"{pct(b, r['hawkeye']):+.1f}" if "hawkeye" in r else "–"
        if "hawkeye" in r:
            base_vs_hk.append(b / r["hawkeye"])
        cs = f"{pct(r['lean'], b) - pct(r['leanr'], b):+.1f}" if "lean" in r and "leanr" in r else "–"
        if "lean" in r and "leanr" in r:
            cost_specific.append(r["lean"] / r["leanr"])
        lines.append(f"| {t} | " + " | ".join(cells) + f" | {bh} | {cs} |")
    lines.append("| **geomean** | " + " | ".join(f"**{geomean_pct(ratios[v]):+.1f}**" for v in variants)
                 + f" | **{geomean_pct(base_vs_hk):+.1f}** | **{geomean_pct(cost_specific):+.1f}** |")
    lines.append("")
    return lines


def main():
    out = ["# M4 results", ""]
    spec = load(M4 / "flat_w50000000_s200000000")
    m1 = load(ROOT / "results" / "m1" / "flat_w50000000_s200000000")
    for t in spec:
        for v in ("lru", "hawkeye"):
            if t in m1 and v in m1[t]:
                spec[t][v] = m1[t][v]
    out += ["## Full length", ""]
    out += full_table(spec, "SPEC CPU2006, flat memory, 50M + 200M", ["lru", "hawkeye", "lean", "leanr", "sbar"])
    out += full_table(load(M4 / "mlpm_w20000000_s60000000"), "Server traces, MLP machine (mlpm), 20M + 60M",
                      ["lru", "hawkeye", "lean", "leanr", "sbar"])

    out += ["## Short tuning / side-effect runs (10M + 30M)", "",
            "Each cell: IPC change vs base, % (in brackets: minus its random-baseline twin = cost-specific part).", ""]
    variants = ["lean", "leanc2", "leanc4", "leanf3", "leanf4", "leannosamp", "wmildfix", "fullfix"]
    for d in ("flat_w10000000_s30000000", "mlpm_w10000000_s30000000"):
        runs = load(M4 / d)
        out.append(f"### {d}")
        out.append("")
        out.append("| Trace | " + " | ".join(variants) + " |")
        out.append("|---|" + "---:|" * len(variants))
        for t in sorted(runs):
            r = runs[t]
            b = r.get("base")
            if b is None:
                continue
            cells = []
            for v in variants:
                if v not in r:
                    cells.append("–")
                    continue
                c = f"{pct(r[v], b):+.1f}"
                if v + "r" in r:
                    c += f" ({pct(r[v], b) - pct(r[v + 'r'], b):+.1f})"
                cells.append(c)
            out.append(f"| {t} | " + " | ".join(cells) + " |")
        out.append("")
    text = "\n".join(out)
    (M4 / "SUMMARY.md").write_text(text + "\n")
    print(text)


if __name__ == "__main__":
    main()
