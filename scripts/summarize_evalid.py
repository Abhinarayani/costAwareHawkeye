#!/usr/bin/env python3
"""Design validation (E-series, 10M + 30M): IPC vs base, average LLC miss cost, LLC load MPKI, cost-specific part
(variant minus its random-cost twin), and how much of the lean -> SBAR gap each variant closes.
Writes results/m4/EVALID.md and prints it."""
import glob
import os
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DIRS = [ROOT / "results/m4/mlpm_w10000000_s30000000", ROOT / "results/m4/flat_w10000000_s30000000"]
TRACES = ["verilator", "finagle-http", "finagle-chirper", "data-serving", "media_stream", "benchbase_wikipedia",
          "429.mcf-184B", "483.xalancbmk-127B"]
VARIANTS = ["lru", "hawkeye", "lean", "e1", "e2", "e2all", "e3", "e123", "sbar"]
TWINS = {"e1": "e1r", "e2": "e2r", "e2all": "e2allr", "e123": "e123r"}


def parse(f):
    s = Path(f).read_text(errors="replace")
    m = re.search(r"CPU 0 cumulative IPC: ([\d.]+) instructions: (\d+)", s)
    if not m:
        return None
    o = {"ipc": float(m.group(1)), "ins": int(m.group(2))}
    m = re.search(r"cpu0->LLC LOAD\s+ACCESS:\s+(\d+)\s+HIT:\s+(\d+)\s+MISS:\s+(\d+)", s)
    o["mpki"] = 1000 * int(m.group(3)) / o["ins"] if m else float("nan")
    o["hit"] = 100 * int(m.group(2)) / max(1, int(m.group(1))) if m else float("nan")
    m = re.search(r"LLC MLP-COST demand fills: \d+ average: ([\d.]+)", s)
    o["cost"] = float(m.group(1)) if m else float("nan")
    return o


def main():
    runs = {}
    for d in DIRS:
        for f in glob.glob(str(d / "*.txt")):
            t, v = os.path.basename(f)[:-4].rsplit(".", 1)
            o = parse(f)
            if o:
                runs.setdefault(t, {})[v] = o
    out = ["# E-series design validation (10M + 30M)", ""]
    out += ["IPC change vs base (Hawkeye + code fix), %. In brackets for e1/e2/e2all/e123: minus the random-cost twin.", ""]
    out.append("| Trace | " + " | ".join(VARIANTS) + " |")
    out.append("|---|" + "---:|" * len(VARIANTS))
    for t in TRACES:
        r = runs.get(t, {})
        b = r.get("base")
        if not b:
            continue
        cells = []
        for v in VARIANTS:
            if v not in r:
                cells.append("–")
                continue
            c = f"{100 * (r[v]['ipc'] / b['ipc'] - 1):+.1f}"
            if v in TWINS and TWINS[v] in r:
                c += f" ({100 * (r[v]['ipc'] - r[TWINS[v]]['ipc']) / b['ipc']:+.1f})"
            cells.append(c)
        out.append(f"| {t} | " + " | ".join(cells) + " |")
    out += ["", "Average LLC miss cost (cycles) / LLC load MPKI / LLC load hit rate %:", ""]
    out.append("| Trace | " + " | ".join(VARIANTS) + " |")
    out.append("|---|" + "---:|" * len(VARIANTS))
    for t in TRACES:
        r = runs.get(t, {})
        if "base" not in r:
            continue
        out.append(f"| {t} | " + " | ".join(
            f"{r[v]['cost']:.0f} / {r[v]['mpki']:.1f} / {r[v]['hit']:.0f}" if v in r else "–" for v in VARIANTS) + " |")
    out += ["", "Share of the lean -> SBAR IPC gap closed (only where SBAR beats lean), %:", ""]
    out.append("| Trace | " + " | ".join(v for v in VARIANTS if v.startswith("e")) + " |")
    out.append("|---|" + "---:|" * sum(v.startswith("e") for v in VARIANTS))
    for t in TRACES:
        r = runs.get(t, {})
        if not all(k in r for k in ("lean", "sbar")) or r["sbar"]["ipc"] <= r["lean"]["ipc"]:
            continue
        gap = r["sbar"]["ipc"] - r["lean"]["ipc"]
        out.append(f"| {t} | " + " | ".join(
            f"{100 * (r[v]['ipc'] - r['lean']['ipc']) / gap:+.0f}" if v in r else "–" for v in VARIANTS if v.startswith("e")) + " |")
    text = "\n".join(out)
    (ROOT / "results/m4/EVALID.md").write_text(text + "\n")
    print(text)


if __name__ == "__main__":
    main()
