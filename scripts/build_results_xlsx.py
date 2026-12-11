#!/usr/bin/env python3
"""Build the results workbook (usage: scripts/build_results_xlsx.py <out.xlsx>; needs openpyxl)

Build ECE752_cost_aware_hawkeye_results.xlsx from results/all_runs.csv and results/design_legend.csv.

Sheets: README, Design Legend, All Runs (every run, raw), Servers Full, SPEC Full, Server Breakdown,
Short Runs, MLP Baseline. Summary numbers are SUMIFS/COUNTIFS formulas over 'All Runs'; charts read the summaries.
"""
import csv
import sys

from openpyxl import Workbook
from openpyxl.chart import BarChart, Reference
from openpyxl.chart.label import DataLabelList
from openpyxl.comments import Comment
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter as L
from openpyxl.worksheet.table import Table, TableStyleInfo

REPO = "/home/vidhya/Documents/ECE752_Project/M2_costAware/costAwareHawkeye"
OUT = sys.argv[1]

FONT = "Arial"
F = Font(name=FONT, size=10)
FB = Font(name=FONT, size=10, bold=True)
FT = Font(name=FONT, size=14, bold=True)
FS = Font(name=FONT, size=9, italic=True, color="555555")
HEAD_FILL = PatternFill("solid", fgColor="DCE9F2")
GEO_FILL = PatternFill("solid", fgColor="E8F3EC")
THIN = Side(style="thin", color="B7C3CC")
BOX = Border(top=THIN, bottom=THIN, left=THIN, right=THIN)
PCT = '+0.0;-0.0;0.0'

rows = list(csv.DictReader(open(f"{REPO}/results/all_runs.csv")))
header = list(rows[0].keys())
legend = list(csv.DictReader(open(f"{REPO}/results/design_legend.csv")))
N = len(rows) + 1  # last data row in All Runs
COL = {h: L(i + 1) for i, h in enumerate(header)}


def rng(name):
    return f"'All Runs'!${COL[name]}$2:${COL[name]}${N}"


def numeric(v):
    if v == "":
        return None
    try:
        return int(v) if v.lstrip("-").isdigit() else float(v)
    except ValueError:
        return v


wb = Workbook()

# ------------------------------------------------------------------ README
ws = wb.active
ws.title = "README"
lines = [
    ("ECE752 Cost-Aware Hawkeye: all simulation results", FT),
    ("Every run of the project from the MLP baseline (Nov 26) to the full-length sweeps (Dec 11), one row each.", F),
    ("", F),
    ("Sheets", FB),
    ("All Runs: every run (1 row per run, 56 columns) read from the simulator logs by scripts/export_all_runs.py. Filterable table.", F),
    ("Design Legend: what each variant name (lru, hc3, lean, e123, e123nid, ...) means, with its exact settings.", F),
    ("Servers Full: 14 server programs, full length (MLP machine, 20M warmup + 60M measured): IPC vs plain Hawkeye, LLC MPKI, local miss rate per design, with charts.", F),
    ("SPEC Full: 12 SPEC CPU2006 programs, full length (M1 machine, 50M + 200M): same tables and charts.", F),
    ("Server Breakdown: the step-by-step gain on servers (code fix -> 16K table -> cost pieces -> guard).", F),
    ("Short Runs: design validation runs (10M + 30M): e123 pieces, random-cost controls, dueling guard.", F),
    ("MLP Baseline: LIN / SBAR from the original MLP baseline (champsim/ and champsim-wp/), IPC vs LRU.", F),
    ("", F),
    ("How to read the numbers", FB),
    ("IPC change columns are percentages: +46.3 means 46.3 % faster than the reference (plain Hawkeye, LRU, or base = Hawkeye + code fix) on the same benchmark and machine.", F),
    ("Geomean rows: geometric mean of (1 + change), shown as a percentage.", F),
    ("MPKI: LLC load misses per 1000 instructions. Local miss rate: LLC load misses / LLC load accesses.", F),
    ("Summary sheets use formulas (SUMIFS / COUNTIFS) over 'All Runs', so they follow the data; charts read the summary tables.", F),
    ("", F),
    ("Machines", FB),
    ("M1 shared machine (SPEC): 4-wide core, ROB 128, 32KB L1s, 256KB L2, 2MB 16-way LLC, flat 200-cycle memory.", F),
    ("MLP paper machine 'mlpm' (servers): 8-wide core, 16KB L1s, no L2, 1MB 16-way LLC, flat ~444-cycle memory.", F),
    ("MLP baseline runs used the same paper machine in two other simulators (champsim/, champsim-wp/): compare within a run set only.", F),
    ("", F),
    ("Caveats", FB),
    ("Compare designs only within one run set (same simulator, machine and run length).", F),
    ("Older logs do not print newer statistics (code/data misses, guard, tiers): those cells are empty.", F),
    ("The first server trial on the MLP machine used cost scale 220 instead of 444 for hc* variants (named in its run set).", F),
    ("Short runs (10M + 30M) are noisier than full-length runs: differences below about 0.5 point may be noise.", F),
    ("", F),
    ("Source: logs under ECE752_Project/results and M2_costAware/costAwareHawkeye/results (branch wp-traces); export by scripts/export_all_runs.py.", FS),
]
for i, (t, f) in enumerate(lines, 1):
    c = ws.cell(row=i, column=1, value=t)
    c.font = f
ws.column_dimensions["A"].width = 150

# ------------------------------------------------------------------ Design Legend
wl = wb.create_sheet("Design Legend")
for j, h in enumerate(["Variant name", "Design family", "Description", "Settings"], 1):
    c = wl.cell(row=1, column=j, value=h)
    c.font, c.fill, c.border = FB, HEAD_FILL, BOX
for i, r in enumerate(legend, 2):
    for j, k in enumerate(["variant", "design_family", "description", "settings"], 1):
        c = wl.cell(row=i, column=j, value=r[k])
        c.font = F
        c.alignment = Alignment(vertical="top", wrap_text=(j >= 3))
for col, w in zip("ABCD", (16, 34, 90, 70)):
    wl.column_dimensions[col].width = w
wl.freeze_panes = "B2"

# ------------------------------------------------------------------ All Runs
wa = wb.create_sheet("All Runs")
for j, h in enumerate(header, 1):
    c = wa.cell(row=1, column=j, value=h)
    c.font = FB
for i, r in enumerate(rows, 2):
    for j, h in enumerate(header, 1):
        v = r[h]
        c = wa.cell(row=i, column=j, value=numeric(v) if j > 13 or h in ("warmup_M", "measured_M") else v)
        c.font = F
        if isinstance(c.value, float):
            c.number_format = "0.00" if "pct" in h else "0.000"
tab = Table(displayName="AllRuns", ref=f"A1:{L(len(header))}{N}")
tab.tableStyleInfo = TableStyleInfo(name="TableStyleLight9", showRowStripes=True)
wa.add_table(tab)
wa.freeze_panes = "I2"
widths = {"simulator": 26, "run_set": 44, "machine": 30, "suite": 18, "benchmark": 20, "variant": 12,
          "design_family": 30, "design_description": 60, "design_settings": 40, "settings_in_log": 40, "log_file": 60}
for j, h in enumerate(header, 1):
    wa.column_dimensions[L(j)].width = widths.get(h, 13)
wa["O1"].comment = Comment("IPC change vs plain Hawkeye on the same benchmark and machine, in percent. "
                           "Full-length SPEC rows use the Hawkeye run of the M1 sweep (same machine and length).", "export")


# ------------------------------------------------------------------ helper to build a summary sheet
def summary_sheet(name, title, note, run_sets, variants, labels, benches, chart_keys):
    """run_sets/variants/labels: per design column. Builds IPC vs Hawkeye, MPKI and local miss rate blocks."""
    s = wb.create_sheet(name)
    s["A1"], s["A2"] = title, note
    s["A1"].font, s["A2"].font = FT, FS
    nd = len(variants)
    blocks = [("IPC change vs plain Hawkeye (%)", "ipc_vs_hawkeye_pct", PCT, "geo"),
              ("LLC load MPKI (misses per 1000 instructions)", "llc_load_mpki", "0.00", "avg"),
              ("LLC load local miss rate (%)", "llc_load_local_miss_rate_pct", "0.0", "avg")]
    pos = {}
    r0 = 4
    for bi, (btitle, metric, fmt, agg) in enumerate(blocks):
        s.cell(row=r0, column=1, value=btitle).font = FB
        # helper rows: run set and variant code (criteria), then the label row
        s.cell(row=r0 + 1, column=1, value="run set").font = FS
        s.cell(row=r0 + 2, column=1, value="variant").font = FS
        s.cell(row=r0 + 3, column=1, value="Benchmark").font = FB
        for k in range(nd):
            col = k + 2
            s.cell(row=r0 + 1, column=col, value=run_sets[k]).font = FS
            s.cell(row=r0 + 2, column=col, value=variants[k]).font = FS
            c = s.cell(row=r0 + 3, column=col, value=labels[k])
            c.font, c.fill, c.border = FB, HEAD_FILL, BOX
            c.alignment = Alignment(wrap_text=True, horizontal="center", vertical="center")
        s.cell(row=r0 + 3, column=1).fill = HEAD_FILL
        s.row_dimensions[r0 + 3].height = 42
        first = r0 + 4
        for i, b in enumerate(benches):
            rr = first + i
            s.cell(row=rr, column=1, value=b).font = F
            for k in range(nd):
                col = k + 2
                cl = L(col)
                crit = (f"{rng('run_set')},{cl}${r0 + 1},{rng('benchmark')},$A{rr},{rng('variant')},{cl}${r0 + 2},"
                        f"{rng('check_tag')},\"\"")
                f = f"=IF(COUNTIFS({crit})=0,\"\",SUMIFS({rng(metric)},{crit}))"
                c = s.cell(row=rr, column=col, value=f)
                c.font, c.number_format, c.border = F, fmt, BOX
        last = first + len(benches) - 1
        gr = last + 1
        s.cell(row=gr, column=1, value="geomean" if agg == "geo" else "average").font = FB
        for k in range(nd):
            col = k + 2
            cl = L(col)
            r_ = f"{cl}{first}:{cl}{last}"
            if agg == "geo":
                f = f"=IF(COUNT({r_})<{len(benches)},\"\",100*(EXP(SUMPRODUCT(LN(1+{r_}/100))/COUNT({r_}))-1))"
            else:
                f = f"=IF(COUNT({r_})=0,\"\",AVERAGE({r_}))"
            c = s.cell(row=gr, column=col, value=f)
            c.font, c.number_format, c.fill, c.border = FB, fmt, GEO_FILL, BOX
        pos[metric] = (r0 + 3, first, last, gr)
        r0 = gr + 3
    s.column_dimensions["A"].width = 22
    for k in range(nd):
        s.column_dimensions[L(k + 2)].width = 13
    s.freeze_panes = "B4"

    # chart data block for selected designs (references the IPC block), to the right
    hdr, first, last, gr = pos["ipc_vs_hawkeye_pct"]
    cstart = nd + 4
    s.cell(row=hdr - 1, column=cstart, value="Chart data: selected designs (linked to the table)").font = FS
    s.cell(row=hdr, column=cstart, value="Benchmark").font = FB
    for i in range(len(benches)):
        s.cell(row=first + i, column=cstart, value=f"=A{first + i}").font = F
    for j, key in enumerate(chart_keys, 1):
        k = variants.index(key)
        src = L(k + 2)
        s.cell(row=hdr, column=cstart + j, value=f"={src}{hdr}").font = FB
        for i in range(len(benches)):
            c = s.cell(row=first + i, column=cstart + j, value=f"={src}{first + i}")
            c.font, c.number_format = F, PCT
        s.column_dimensions[L(cstart + j)].width = 12
    s.column_dimensions[L(cstart)].width = 22

    # chart 1: geomean per design
    ch = BarChart()
    ch.type = "col"
    ch.title = f"{title}: geomean IPC change vs plain Hawkeye (%)"
    ch.y_axis.title = "IPC change vs Hawkeye (%)"
    ch.add_data(Reference(s, min_col=2, max_col=nd + 1, min_row=gr, max_row=gr), from_rows=True, titles_from_data=False)
    ch.set_categories(Reference(s, min_col=2, max_col=nd + 1, min_row=hdr, max_row=hdr))
    ch.legend = None
    ch.dataLabels = DataLabelList()
    ch.dataLabels.showVal = True
    ch.dataLabels.numFmt = "0.0"
    style_chart(ch, 30, 11)
    s.add_chart(ch, f"{L(nd + 4)}{last + 4}")

    # chart 2: per-benchmark clustered bars for selected designs
    ch2 = BarChart()
    ch2.type = "bar"
    ch2.title = f"{title}: per benchmark, IPC change vs plain Hawkeye (%)"
    ch2.x_axis.title = None
    ch2.y_axis.title = "IPC change vs Hawkeye (%)"
    ch2.add_data(Reference(s, min_col=cstart + 1, max_col=cstart + len(chart_keys), min_row=hdr, max_row=last), titles_from_data=True)
    ch2.set_categories(Reference(s, min_col=cstart, min_row=first, max_row=last))
    style_chart(ch2, 30, 18)
    s.add_chart(ch2, f"{L(nd + 4)}{last + 28}")

    # chart 3: average MPKI per design
    mh, mf, ml, mg = pos["llc_load_mpki"]
    ch3 = BarChart()
    ch3.type = "col"
    ch3.title = f"{title}: average LLC load MPKI (lower is better)"
    ch3.y_axis.title = "LLC load MPKI"
    ch3.add_data(Reference(s, min_col=2, max_col=nd + 1, min_row=mg, max_row=mg), from_rows=True, titles_from_data=False)
    ch3.set_categories(Reference(s, min_col=2, max_col=nd + 1, min_row=mh, max_row=mh))
    ch3.legend = None
    ch3.dataLabels = DataLabelList()
    ch3.dataLabels.showVal = True
    ch3.dataLabels.numFmt = "0.00"
    style_chart(ch3, 30, 11)
    s.add_chart(ch3, f"{L(nd + 4)}{last + 66}")
    return s, pos


def style_chart(ch, w, h):
    ch.width, ch.height = w, h
    ch.roundedCorners = False
    if ch.legend is not None:
        ch.legend.overlay = False
        ch.legend.position = "b"
    if ch.title is not None:
        try:
            ch.title.overlay = False
        except AttributeError:
            pass
    ch.x_axis.delete = False
    ch.y_axis.delete = False
    ch.y_axis.majorGridlines = ch.y_axis.majorGridlines


def bench_list(run_set_name):
    return sorted({r["benchmark"] for r in rows if r["run_set"] == run_set_name and r["variant"] == "base"})


SRV = "Full-length servers (Dec 10-11)"
SPF = "Full-length SPEC (Dec 10-11)"
M1S = "M1/M3 full SPEC sweep (Dec 9)"

srv_variants = ["lru", "hawkeye", "m3", "m3s16", "base", "s16", "s16v", "cheap3", "lean", "leanr", "e123k2", "e123ni", "e123nid",
                "e123", "e123r", "sbar"]
srv_labels = ["LRU", "Hawkeye", "M3 (design 1)", "M3 + 16K", "Code fix (base)", "s16: + 16K", "s16v: + 16K + valve",
              "cheap3: cost ins., 2K", "Lean (design 2)", "Lean, random", "e123, 2K", "e123ni: no cost ins.",
              "e123nid: + guard", "e123 (design 3)", "e123, random", "SBAR (MLP)"]
summary_sheet("Servers Full", "Server programs, full length",
              "MLP paper machine, 20M warmup + 60M measured. Design names explained in 'Design Legend'.",
              [SRV] * len(srv_variants), srv_variants, srv_labels, bench_list(SRV), ["lean", "e123", "e123nid", "sbar"])

spec_variants = ["lru", "hawkeye", "hc3", "m3s16", "base", "cheap3", "lean", "leanr", "e123k2", "e123ni", "e123nid", "e123",
                 "e123r", "sbar"]
spec_runsets = [M1S, M1S, M1S] + [SPF] * (len(spec_variants) - 3)
spec_labels = ["LRU", "Hawkeye", "M3 (design 1)", "M3 + 16K", "Code fix (base)", "cheap3: cost ins., 2K", "Lean (design 2)",
               "Lean, random", "e123, 2K", "e123ni: no cost ins.", "e123nid: + guard", "e123 (design 3)", "e123, random",
               "SBAR (MLP)"]
summary_sheet("SPEC Full", "SPEC CPU2006, full length",
              "M1 machine, 50M warmup + 200M measured. LRU, Hawkeye and M3 come from the Dec 9 sweep on the same machine.",
              spec_runsets, spec_variants, spec_labels, bench_list(SPF), ["lean", "e123", "e123nid", "sbar"])

# ------------------------------------------------------------------ Server Breakdown
wbk = wb.create_sheet("Server Breakdown")
wbk["A1"], wbk["A2"] = "Server programs: where the gain comes from", "Each step adds one piece; values are the geomean row of 'Servers Full' (linked)."
wbk["A1"].font, wbk["A2"].font = FT, FS
steps = [("Plain Hawkeye", "hawkeye", "reference"),
         ("+ code fix", "base", "code lines always 'keep'"),
         ("+ 16K table (s16)", "s16", "16K-entry predictor, no cost"),
         ("+ code safety valve (s16v)", "s16v", "kept code starts at level 2, no cost"),
         ("+ cost eviction, no cost insertion (e123ni)", "e123ni", "E2 cost eviction over every line"),
         ("+ dueling guard (e123nid)", "e123nid", "leader sets pick Hawkeye's or the cost eviction"),
         ("Lean: base + 16K + cheap data at level 3", "lean", "cost at insertion only"),
         ("e123: Lean + code in cost path + cost eviction + valve", "e123", "design 3"),
         ("e123 with random costs", "e123r", "control: same policy, no cost information"),
         ("SBAR (MLP-aware replacement)", "sbar", "external baseline")]
for j, h in enumerate(["Step", "What it adds", "Geomean IPC vs Hawkeye (%)"], 1):
    c = wbk.cell(row=4, column=j, value=h)
    c.font, c.fill, c.border = FB, HEAD_FILL, BOX
gr_srv = 7 + len(bench_list(SRV)) + 1  # geomean row in Servers Full (block 1)
for i, (label, var, what) in enumerate(steps, 5):
    k = srv_variants.index(var)
    wbk.cell(row=i, column=1, value=label).font = F
    wbk.cell(row=i, column=2, value=what).font = F
    c = wbk.cell(row=i, column=3, value=f"='Servers Full'!{L(k + 2)}{gr_srv}")
    c.font, c.number_format, c.border = FB, PCT, BOX
wbk.column_dimensions["A"].width = 52
wbk.column_dimensions["B"].width = 48
wbk.column_dimensions["C"].width = 26
ch = BarChart()
ch.type = "bar"
ch.title = "Server geomean IPC change vs plain Hawkeye (%), by step"
ch.add_data(Reference(wbk, min_col=3, min_row=5, max_row=4 + len(steps)), titles_from_data=False)
ch.set_categories(Reference(wbk, min_col=1, min_row=5, max_row=4 + len(steps)))
ch.legend = None
ch.dataLabels = DataLabelList()
ch.dataLabels.showVal = True
ch.dataLabels.numFmt = "0.0"
ch.x_axis.scaling.orientation = "maxMin"
style_chart(ch, 26, 12)
wbk.add_chart(ch, "A17")

# ------------------------------------------------------------------ Short Runs (vs base)
wsr = wb.create_sheet("Short Runs")
wsr["A1"], wsr["A2"] = "Design validation runs (10M warmup + 30M measured)", \
    "IPC change vs base (Hawkeye + code fix), %. Empty = not run for that benchmark. Short runs: differences below ~0.5 may be noise."
wsr["A1"].font, wsr["A2"].font = FT, FS
SS = {"mlpm": "Short runs: ablation, tuning, E-series, guard tests (servers)",
      "flat": "Short runs: ablation, tuning, E-series, guard tests (SPEC)"}
sr_vars = ["lean", "e1", "e2", "e2all", "e3", "e123", "e123r", "e123d", "sbar"]
sr_labels = ["Lean", "E1: code in cost path", "E2: M3 rule", "E2all: cost eviction all lines", "E3: code valve", "e123",
             "e123, random", "e123 + guard", "SBAR"]
sr_benches = [("verilator", "mlpm"), ("finagle-http", "mlpm"), ("finagle-chirper", "mlpm"), ("data-serving", "mlpm"),
              ("media_stream", "mlpm"), ("benchbase_wikipedia", "mlpm"), ("429.mcf-184B", "flat"), ("483.xalancbmk-127B", "flat"),
              ("482.sphinx3-234B", "flat"), ("470.lbm-1274B", "flat"), ("462.libquantum-1343B", "flat"),
              ("450.soplex-247B", "flat"), ("471.omnetpp-188B", "flat")]
wsr.cell(row=4, column=1, value="Benchmark").font = FB
wsr.cell(row=4, column=2, value="run set").font = FS
for k, lab in enumerate(sr_labels):
    c = wsr.cell(row=4, column=k + 3, value=lab)
    c.font, c.fill, c.border = FB, HEAD_FILL, BOX
    c.alignment = Alignment(wrap_text=True, horizontal="center")
    wsr.cell(row=3, column=k + 3, value=sr_vars[k]).font = FS
wsr.row_dimensions[4].height = 42
for i, (b, m) in enumerate(sr_benches, 5):
    wsr.cell(row=i, column=1, value=b).font = F
    wsr.cell(row=i, column=2, value=SS[m]).font = FS
    for k in range(len(sr_vars)):
        cl = L(k + 3)
        crit = f"{rng('run_set')},$B{i},{rng('benchmark')},$A{i},{rng('variant')},{cl}$3,{rng('check_tag')},\"\""
        c = wsr.cell(row=i, column=k + 3, value=f"=IF(COUNTIFS({crit})=0,\"\",SUMIFS({rng('ipc_vs_base_pct')},{crit}))")
        c.font, c.number_format, c.border = F, PCT, BOX
wsr.column_dimensions["A"].width = 22
wsr.column_dimensions["B"].width = 12
for k in range(len(sr_vars)):
    wsr.column_dimensions[L(k + 3)].width = 13
ch = BarChart()
ch.type = "bar"
ch.title = "Validation runs: Lean vs e123 vs e123 + guard vs SBAR (IPC change vs base, %)"
for col in (3, 8, 10, 11):  # lean, e123, e123d, sbar
    ch.add_data(Reference(wsr, min_col=col, min_row=4, max_row=4 + len(sr_benches)), titles_from_data=True)
ch.set_categories(Reference(wsr, min_col=1, min_row=5, max_row=4 + len(sr_benches)))
ch.x_axis.scaling.orientation = "maxMin"
style_chart(ch, 30, 18)
wsr.add_chart(ch, "A20")

# ------------------------------------------------------------------ MLP Baseline
wm = wb.create_sheet("MLP Baseline")
wm["A1"], wm["A2"] = "MLP-aware replacement baseline (LIN / SBAR), IPC change vs LRU (%)", \
    "Original MLP baseline: champsim/ (SPEC, 50M + 100M) and champsim-wp/ (servers, 20M + 60M, wrong path on and off). Paper machine."
wm["A1"].font, wm["A2"].font = FT, FS
blocks = [("SPEC CPU2006 (champsim/)", "MLP baseline full SPEC sweep (Nov 26)", ["lin", "sbar"], ["LIN", "SBAR"]),
          ("Servers, wrong path OFF (champsim-wp/)", "MLP on wrong-path fork, wrong path OFF", ["lin", "sbar"], ["LIN", "SBAR"]),
          ("Servers, wrong path ON (champsim-wp/)", "MLP on wrong-path fork, wrong path ON", ["lin", "sbar"], ["LIN", "SBAR"])]
r0 = 4
for btitle, rs, vars_, labs in blocks:
    benches = sorted({r["benchmark"] for r in rows if r["run_set"] == rs and r["variant"] == "lru"})
    wm.cell(row=r0, column=1, value=btitle).font = FB
    wm.cell(row=r0 + 1, column=1, value=rs).font = FS
    wm.cell(row=r0 + 2, column=1, value="Benchmark").font = FB
    wm.cell(row=r0 + 2, column=1).fill = HEAD_FILL
    for k, (v, lab) in enumerate(zip(vars_, labs)):
        wm.cell(row=r0 + 1, column=k + 2, value=v).font = FS
        c = wm.cell(row=r0 + 2, column=k + 2, value=lab)
        c.font, c.fill, c.border = FB, HEAD_FILL, BOX
    first = r0 + 3
    for i, b in enumerate(benches):
        rr = first + i
        wm.cell(row=rr, column=1, value=b).font = F
        for k in range(len(vars_)):
            cl = L(k + 2)
            crit = f"{rng('run_set')},$A${r0 + 1},{rng('benchmark')},$A{rr},{rng('variant')},{cl}${r0 + 1}"
            c = wm.cell(row=rr, column=k + 2, value=f"=IF(COUNTIFS({crit})=0,\"\",SUMIFS({rng('ipc_vs_lru_pct')},{crit}))")
            c.font, c.number_format, c.border = F, PCT, BOX
    last = first + len(benches) - 1
    gr = last + 1
    wm.cell(row=gr, column=1, value="geomean").font = FB
    for k in range(len(vars_)):
        cl = L(k + 2)
        r_ = f"{cl}{first}:{cl}{last}"
        c = wm.cell(row=gr, column=k + 2, value=f"=IF(COUNT({r_})<{len(benches)},\"\",100*(EXP(SUMPRODUCT(LN(1+{r_}/100))/COUNT({r_}))-1))")
        c.font, c.number_format, c.fill, c.border = FB, PCT, GEO_FILL, BOX
    ch = BarChart()
    ch.type = "bar"
    ch.title = f"{btitle}: IPC change vs LRU (%)"
    ch.add_data(Reference(wm, min_col=2, max_col=1 + len(vars_), min_row=r0 + 2, max_row=last), titles_from_data=True)
    ch.set_categories(Reference(wm, min_col=1, min_row=first, max_row=last))
    ch.x_axis.scaling.orientation = "maxMin"
    style_chart(ch, 22, 12)
    wm.add_chart(ch, f"E{r0}")
    r0 = max(gr + 3, r0 + 26)
wm.column_dimensions["A"].width = 26
wm.column_dimensions["B"].width = 12
wm.column_dimensions["C"].width = 12

wb.save(OUT)
print("saved", OUT, "rows", len(rows))
