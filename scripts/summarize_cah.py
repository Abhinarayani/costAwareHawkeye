#!/usr/bin/env python3
"""Summarize a scripts/run_cah.sh results directory: IPC, LLC load MPKI and each policy's change against LRU.

Usage: scripts/summarize_cah.py results/m1/<memory>_w<warmup>_s<sim>
Writes summary.csv and summary.txt into that directory and prints the table.
Flags runs that are missing, did not finish, or measured fewer instructions than requested (trace too short).
"""
import csv
import math
import re
import sys
from pathlib import Path

IPC_RE = re.compile(r"^CPU 0 cumulative IPC: (\S+) instructions: (\d+) cycles: (\d+)", re.M)
LOAD_RE = re.compile(r"cpu0->LLC LOAD\s+ACCESS:\s+(\d+)\s+HIT:\s+(\d+)\s+MISS:\s+(\d+)")
LAT_RE = re.compile(r"cpu0->LLC AVERAGE MISS LATENCY: (\S+) cycles")
SIM_RE = re.compile(r"_s(\d+)$")
COST_RE = re.compile(r"^Hawkeye-cost: decisions (\d+) changed (\d+)", re.M)


def parse(path):
    text = path.read_text(errors="replace") if path.exists() else ""
    m = IPC_RE.search(text)
    if not m:
        return None
    load = LOAD_RE.search(text)
    lat = LAT_RE.search(text)
    instr = int(m.group(2))
    misses = int(load.group(3)) if load else 0
    cost = COST_RE.search(text)
    return {"ipc": float(m.group(1)), "instr": instr, "cycles": int(m.group(3)), "mpki": 1000.0 * misses / instr,
            "lat": float(lat.group(1)) if lat else float("nan"),
            "changed": 100.0 * int(cost.group(2)) / int(cost.group(1)) if cost and int(cost.group(1)) > 0 else None}


def main():
    out = Path(sys.argv[1])
    sim = int(SIM_RE.search(out.name).group(1)) if SIM_RE.search(out.name) else None
    runs = {}
    for f in sorted(out.glob("*.txt")):
        if f.name.startswith("summary"):
            continue
        trace, policy = f.stem.rsplit(".", 1)
        runs.setdefault(trace, {})[policy] = parse(f)
    policies = sorted({p for r in runs.values() for p in r}, key=lambda p: (p != "lru", p != "hawkeye", p))
    others = [p for p in policies if p != "lru"]
    # cost-aware variants are also compared with plain Hawkeye
    vs_hk = [p for p in policies if p not in ("lru", "hawkeye")] if "hawkeye" in policies else []

    header = ["trace"] + [f"{p}_ipc" for p in policies] + [f"{p}_mpki" for p in policies] + ["lru_llc_miss_lat"]
    header += [f"{p}_ipc_vs_lru_%" for p in others] + [f"{p}_mpki_vs_lru_%" for p in others]
    header += [f"{p}_ipc_vs_hawkeye_%" for p in vs_hk] + [f"{p}_mpki_vs_hawkeye_%" for p in vs_hk]
    header += [f"{p}_changed_victims_%" for p in vs_hk]
    rows, warnings, gains = [], [], {p: [] for p in others}
    gains_hk = {p: [] for p in vs_hk}
    for trace in sorted(runs):
        r = runs[trace]
        row = [trace]
        for p in policies:
            if r.get(p) is None:
                warnings.append(f"{trace}.{p}: missing or not finished")
            elif sim and r[p]["instr"] < sim:
                warnings.append(f"{trace}.{p}: measured {r[p]['instr']} < {sim} instructions (trace too short)")
        row += [f"{r[p]['ipc']:.4f}" if r.get(p) else "" for p in policies]
        row += [f"{r[p]['mpki']:.2f}" if r.get(p) else "" for p in policies]
        row.append(f"{r['lru']['lat']:.1f}" if r.get("lru") else "")
        for p in others:
            ok = r.get(p) and r.get("lru")
            row.append(f"{100 * (r[p]['ipc'] / r['lru']['ipc'] - 1):+.1f}" if ok else "")
            if ok:
                gains[p].append(r[p]["ipc"] / r["lru"]["ipc"])
        for p in others:
            ok = r.get(p) and r.get("lru") and r["lru"]["mpki"] > 0
            row.append(f"{100 * (r[p]['mpki'] / r['lru']['mpki'] - 1):+.1f}" if ok else "")
        for p in vs_hk:
            ok = r.get(p) and r.get("hawkeye")
            row.append(f"{100 * (r[p]['ipc'] / r['hawkeye']['ipc'] - 1):+.2f}" if ok else "")
            if ok:
                gains_hk[p].append(r[p]["ipc"] / r["hawkeye"]["ipc"])
        for p in vs_hk:
            ok = r.get(p) and r.get("hawkeye") and r["hawkeye"]["mpki"] > 0
            row.append(f"{100 * (r[p]['mpki'] / r['hawkeye']['mpki'] - 1):+.2f}" if ok else "")
        for p in vs_hk:
            row.append(f"{r[p]['changed']:.1f}" if r.get(p) and r[p]["changed"] is not None else "")
        rows.append(row)

    with open(out / "summary.csv", "w", newline="") as f:
        csv.writer(f).writerows([header] + rows)
    widths = [max(len(str(x)) for x in col) for col in zip(header, *rows)]
    lines = ["  ".join(str(x).rjust(w) for x, w in zip(r, widths)) for r in [header] + rows]
    for p in others:
        if gains[p]:
            g = math.exp(sum(map(math.log, gains[p])) / len(gains[p]))
            lines.append(f"geomean IPC {p} vs lru: {100 * (g - 1):+.1f}% over {len(gains[p])} traces")
    for p in vs_hk:
        if gains_hk[p]:
            g = math.exp(sum(map(math.log, gains_hk[p])) / len(gains_hk[p]))
            lines.append(f"geomean IPC {p} vs hawkeye: {100 * (g - 1):+.2f}% over {len(gains_hk[p])} traces")
    lines += [f"WARNING {w}" for w in warnings]
    (out / "summary.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
