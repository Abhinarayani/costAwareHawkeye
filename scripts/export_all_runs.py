#!/usr/bin/env python3
"""Export every simulation run of the project (from the MLP baseline on) to one CSV, plus a design legend.

Walks the result folders of both simulators:
  - this repository (team ChampSim, branch wp-traces): results/m1, m2, m3, wp, m4, offline/seeds
  - the MLP baseline in the project folder (../../results): champsim/ and champsim-wp/ runs
and reads each finished log (a line "CPU 0 cumulative IPC"). Every row says which design ran, in words.

Output: results/all_runs.csv (one row per run) and results/design_legend.csv (one row per design name).
Usage: scripts/export_all_runs.py
"""
import csv
import os
import re
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
PROJECT = REPO.parent.parent  # ECE752_Project

M1_MACHINE = "M1 shared machine: 4-wide core, ROB 128, 32KB L1s, 256KB L2, 2MB 16-way LLC, flat 200-cycle memory"
MLPM_MACHINE = "MLP paper machine (mlpm): 8-wide core, 16KB L1s, no L2, 1MB 16-way LLC, flat ~444-cycle memory"
BASELINE_MACHINE = "MLP paper machine in champsim/ (MLP baseline): 8-wide, no L2, 1MB LLC, ~444-cycle memory"
WP_MACHINE = "MLP paper machine in champsim-wp/ (wrong-path fork): 8-wide, no L2, 1MB LLC, ~444-cycle memory"

# ---------------------------------------------------------------- design legend
# name -> (design family, plain description, settings)
CODE_FIX = "code fix (instruction-fetch lines always 'keep')"
LEGEND = {
    # plain policies
    "lru": ("Baseline", "LRU replacement", "replacement lru"),
    "hawkeye": ("Baseline", "Plain Hawkeye (CRC-2 version, team port with M0 bug fixes)", "replacement hawkeye"),
    "hawkeye_cost": ("Design 1 module", "hawkeye_cost with all switches off = plain Hawkeye", "replacement hawkeye_cost, defaults"),
    # design 1 (M3, cost-aware branch)
    "hc0": ("Design 1: M3 (cost-aware branch)", "M3 with lambda 0 = plain Hawkeye (identity check)", "CAH_LAMBDA_Q=0"),
    "hc1": ("Design 1: M3 (cost-aware branch)", "M3 eviction tie-break: when every line is 'keep', evict max 4*level - 1*line cost", "CAH_LAMBDA_Q=1"),
    "hc2": ("Design 1: M3 (cost-aware branch)", "M3 eviction tie-break with lambda 2", "CAH_LAMBDA_Q=2"),
    "hc3": ("Design 1: M3 (cost-aware branch)", "M3 eviction tie-break with lambda 3 (the M3 design point)", "CAH_LAMBDA_Q=3"),
    "hc2rand": ("Design 1: M3 control", "M3 lambda 2 with random line costs (control)", "CAH_LAMBDA_Q=2 CAH_COST_MODE=random"),
    "hc2inv": ("Design 1: M3 control", "M3 lambda 2 with inverted line costs (control)", "CAH_LAMBDA_Q=2 CAH_COST_MODE=inverted"),
    "m3": ("Design 1: M3 (cost-aware branch)", "M3 (lambda 3 eviction tie-break), Hawkeye 2K predictor, no code fix", "CAH_LAMBDA_Q=3 CAH_IFETCH=normal"),
    "m3s16": ("Design 1 + 16K table", "M3 (lambda 3 tie-break) with a 16K-entry predictor, no code fix", "CAH_LAMBDA_Q=3 CAH_IFETCH=normal CAH_SHCT_BITS=14"),
    # early WP trials (wp/ folders, offline seeds)
    "hc0if": ("Code fix trial", "Hawkeye + " + CODE_FIX, "CAH_LAMBDA_Q=0 CAH_IFETCH=friendly"),
    "hc3if": ("Code fix trial", "M3 lambda 3 + " + CODE_FIX, "CAH_LAMBDA_Q=3 CAH_IFETCH=friendly"),
    "hc2if": ("Code fix trial", "M3 lambda 2 + " + CODE_FIX, "CAH_LAMBDA_Q=2 CAH_IFETCH=friendly"),
    "hc2randif": ("Code fix trial control", "M3 lambda 2 + code fix, random line costs", "CAH_LAMBDA_Q=2 CAH_IFETCH=friendly CAH_COST_MODE=random"),
    "hc2randif1": ("Code fix trial control", "M3 lambda 2 + code fix, random costs, seed 1", "... CAH_COST_MODE=random CAH_SEED=1"),
    "hc2randif2": ("Code fix trial control", "M3 lambda 2 + code fix, random costs, seed 2", "... CAH_COST_MODE=random CAH_SEED=2"),
    "hc2randif3": ("Code fix trial control", "M3 lambda 2 + code fix, random costs, seed 3", "... CAH_COST_MODE=random CAH_SEED=3"),
    # design v1 ablation and Lean (design 2)
    "base": ("Base", "Hawkeye + " + CODE_FIX + ", no cost (the base the cost designs build on)", "CAH_IFETCH=friendly"),
    "s16": ("Table size", "Base + 16K-entry predictor (no cost)", "base + CAH_SHCT_BITS=14"),
    "s16v": ("Table size + code valve", "Base + 16K predictor + code safety valve (kept code starts at level 2); no cost anywhere", "base + CAH_SHCT_BITS=14 CAH_IFETCH_RRPV=2"),
    "cheap3": ("Cost at insertion (2K)", "Base + cheap 'keep' data starts at level 3 (cost at insertion), Hawkeye 2K predictor", "base + CAH_CHEAP_RRPV=3"),
    "exp6": ("Design v1 piece (dropped)", "Base + expensive near-threshold 'don't keep' data starts at level 6", "base + CAH_EXP_RRPV=6"),
    "wmild": ("Design v1 piece (dropped)", "Base + cost-weighted training (OPT-hit step 1 / 1.5 / 2 by cost tier)", "base + CAH_TRAIN_W=1,1.5,2"),
    "full": ("Design v1 (all pieces)", "Base + 16K + cheap3 + exp6 + weighted training", "base + CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3 CAH_EXP_RRPV=6 CAH_TRAIN_W=1,1.5,2"),
    "fullrand": ("Design v1 control", "Design v1 with random cost tiers", "full + CAH_COST_MODE=random"),
    "fullinv": ("Design v1 control", "Design v1 with inverted cost tiers", "full + CAH_COST_MODE=inverted"),
    "fullfix": ("Design v1 + side-effect fixes", "Design v1, no tiered insertion in sampled sets, detraining weighted like training", "full + CAH_TIER_SAMPLED=0 CAH_DETRAIN_W=1"),
    "wmildfix": ("Design v1 piece + fix", "Weighted training with detraining weighted the same way", "base + CAH_TRAIN_W=1,1.5,2 CAH_DETRAIN_W=1"),
    "lean": ("Design 2: Lean", "Base + 16K predictor + cheap 'keep' data starts at level 3 (cost at insertion)", "base + CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3"),
    "leanr": ("Design 2 control", "Lean with demoted data chosen at random (same share), no cost information", "lean + CAH_CHEAP_SELECT=random"),
    "leanc2": ("Design 2 tuning", "Lean with cheap data at level 2", "lean + CAH_CHEAP_RRPV=2"),
    "leanc4": ("Design 2 tuning", "Lean with cheap data at level 4", "lean + CAH_CHEAP_RRPV=4"),
    "leanf3": ("Design 2 tuning", "Lean with 'cheap' = below 0.3 x isolated-miss cost", "lean + CAH_CHEAP_FRAC=0.3"),
    "leanf4": ("Design 2 tuning", "Lean with 'cheap' = below 0.4 x isolated-miss cost", "lean + CAH_CHEAP_FRAC=0.4"),
    "leannosamp": ("Design 2 + side-effect fix", "Lean without tiered insertion in Hawkeye's 32 sampled sets", "lean + CAH_TIER_SAMPLED=0"),
    "leanc2r": ("Design 2 tuning control", "leanc2 with random demotion", "leanc2 + CAH_CHEAP_SELECT=random"),
    "leanc4r": ("Design 2 tuning control", "leanc4 with random demotion", "leanc4 + CAH_CHEAP_SELECT=random"),
    "leanf3r": ("Design 2 tuning control", "leanf3 with random demotion", "leanf3 + CAH_CHEAP_SELECT=random"),
    "leanf4r": ("Design 2 tuning control", "leanf4 with random demotion", "leanf4 + CAH_CHEAP_SELECT=random"),
    "leannosampr": ("Design 2 control", "leannosamp with random demotion", "leannosamp + CAH_CHEAP_SELECT=random"),
    # E-series and design 3
    "e1": ("Design 3 piece E1", "Lean + code fills also take the cost path (cheap code demoted)", "lean + CAH_TIER_IFETCH=1"),
    "e1r": ("Design 3 piece control", "E1 with random demotion", "e1 + CAH_CHEAP_SELECT=random"),
    "e2": ("Design 3 piece E2 (M3 rule)", "Lean + M3 eviction tie-break lambda 3 (only all-'keep' sets)", "lean + CAH_LAMBDA_Q=3"),
    "e2r": ("Design 3 piece control", "E2 with random costs", "e2 + CAH_COST_MODE=random"),
    "e2all": ("Design 3 piece E2", "Lean + cost eviction over every line: evict max 4*level - 3*cost (LIN-like)", "lean + CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1"),
    "e2allr": ("Design 3 piece control", "E2all with random costs", "e2all + CAH_COST_MODE=random"),
    "e3": ("Design 3 piece E3", "Lean + code safety valve: kept code starts at level 2", "lean + CAH_IFETCH_RRPV=2"),
    "e123": ("Design 3: e123", "Lean + E1 (code in cost path) + E2 (cost eviction over every line, lambda 3) + E3 (code safety valve)", "lean + CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2"),
    "e123r": ("Design 3 control", "e123 with random costs (same policy, no cost information)", "e123 + CAH_COST_MODE=random"),
    "e123k2": ("Design 3, 2K table", "e123 with Hawkeye's 2K predictor instead of 16K", "e123 without CAH_SHCT_BITS=14"),
    "e123ni": ("Design 3 without cost at insertion", "Base + 16K + cost eviction over every line + code safety valve; no cheap-data demotion, code not in cost path", "base + CAH_SHCT_BITS=14 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2"),
    # design 4
    "e123d": ("Design 4: e123 + dueling guard", "e123; leader sets duel Hawkeye's eviction against the cost eviction by measured miss cost, other sets follow the winner", "e123 + CAH_DUEL=1"),
    "e123nid": ("Design 4 variant", "e123ni + dueling guard (no cost at insertion)", "e123ni + CAH_DUEL=1"),
    # MLP-aware replacement
    "mlplru": ("MLP module check", "mlp_aware module in LRU mode (identity check)", "MLP_POLICY=lru"),
    "sbar": ("Baseline: MLP-aware SBAR", "SBAR (Qureshi ISCA'06): leader sets choose between LIN (cost-aware) and LRU", "MLP_POLICY=sbar"),
    "lin": ("Baseline: MLP-aware LIN", "LIN (Qureshi ISCA'06): evict min of recency + lambda*cost", "MLP_POLICY=lin"),
    "lin0": ("MLP check", "LIN with lambda 0 = LRU (identity check)", "MLP_POLICY=lin MLP_LAMBDA=0"),
    "lin_l0": ("MLP check", "LIN with lambda 0 = LRU (identity check)", "MLP_POLICY=lin MLP_LAMBDA=0"),
    "cp": ("CWP reproduction", "Stock ChampSim-WP, correct path only", "no --wrong_path"),
    "wp": ("CWP reproduction", "Stock ChampSim-WP with wrong-path execution", "--wrong_path"),
}


# Wrong-path verification runs (results/wp_verify*): <bench>_<policy>[_<mode>]
WP_MODES = {
    "always": "wrong-path misses always counted in the MLP cost",
    "never": "wrong-path misses never counted in the MLP cost",
    "squash": "wrong-path misses counted until squashed (paper rule, final choice)",
    "cost0": "superseded MLP wrong-path cost rule, variant 0",
    "cost1": "superseded MLP wrong-path cost rule, variant 1",
}
LEGEND.update({
    "stock": ("WP verification", "Unmodified ChampSim-WP (no MLP code), identity reference", "stock champsim-wp"),
    "stock_wp": ("WP smoke test", "Unmodified ChampSim-WP, wrong path on", "stock, --wrong_path"),
    "stock_nowp": ("WP smoke test", "Unmodified ChampSim-WP, wrong path off", "stock"),
    "predict": ("WP verification", "Synthetic branch trace, branches predicted correctly", "synthetic"),
    "mispredict": ("WP verification", "Synthetic branch trace with mispredicted branches", "synthetic"),
    "tiny_lru": ("MLP smoke test", "Tiny trace, LRU", "MLP_POLICY=lru"),
})
for _mode, _text in list(WP_MODES.items())[:3]:
    LEGEND[_mode] = ("WP verification", "Wrong-path load test trace; " + _text, "MLP_WP_COST=" + _mode)


def legend_for(variant):
    if variant in LEGEND:
        return LEGEND[variant]
    if "_" in variant:
        pol, mode = variant.split("_", 1)
        if pol in LEGEND and mode in WP_MODES:
            fam, desc, sett = LEGEND[pol]
            return ("WP verification: " + fam, desc + "; " + WP_MODES[mode], sett + " MLP_WP_COST=" + mode)
    return ("Other / check run", "see log", "")


# ---------------------------------------------------------------- run sets
def team_sets():
    r = REPO / "results"
    sets = [
        (r / "m1/flat_w50000000_s200000000", "M1/M3 full SPEC sweep (Dec 9)", M1_MACHINE, 50, 200),
        (r / "m2", "M2 cost-meter checks", M1_MACHINE, 2, 10),
        (r / "m3", "M3 checks (mcf)", M1_MACHINE, 2, 10),
        (r / "wp/flat_w20000000_s60000000", "First server-trace trial, M1 machine (Dec 9)", M1_MACHINE, 20, 60),
        (r / "wp/mlpm_w20000000_s60000000", "First server-trace trial, MLP machine (Dec 9; hc* used L_iso 220)", MLPM_MACHINE, 20, 60),
        (r / "m4/flat_w10000000_s30000000", "Short runs: ablation, tuning, E-series, guard tests (SPEC)", M1_MACHINE, 10, 30),
        (r / "m4/mlpm_w10000000_s30000000", "Short runs: ablation, tuning, E-series, guard tests (servers)", MLPM_MACHINE, 10, 30),
        (r / "m4/flat_w50000000_s200000000", "Full-length SPEC (Dec 10-11)", M1_MACHINE, 50, 200),
        (r / "m4/mlpm_w20000000_s60000000", "Full-length servers (Dec 10-11)", MLPM_MACHINE, 20, 60),
        (r / "offline/seeds", "Random-cost seed noise check", MLPM_MACHINE, 20, 60),
    ]
    return [("team ChampSim (wp-traces)",) + s for s in sets]


def baseline_sets():
    r = PROJECT / "results"
    sets = [
        ("MLP baseline (champsim/)", r / "w50000000_s100000000_b60", "MLP baseline full SPEC sweep (Nov 26)", BASELINE_MACHINE, 50, 100),
        ("MLP baseline (champsim/)", r / "w10000000_s10000000_b60", "MLP baseline short trial", BASELINE_MACHINE, 10, 10),
        ("MLP baseline (champsim/)", r / "synthetic", "MLP baseline synthetic correctness traces", BASELINE_MACHINE, None, None),
        ("MLP baseline (champsim/)", r / "smoke", "MLP baseline smoke test", BASELINE_MACHINE, None, None),
        ("MLP baseline (champsim-wp/)", r / "wp/w20000000_s60000000_b60_wp", "MLP on wrong-path fork, wrong path ON", WP_MACHINE, 20, 60),
        ("MLP baseline (champsim-wp/)", r / "wp/w20000000_s60000000_b60_nowp", "MLP on wrong-path fork, wrong path OFF", WP_MACHINE, 20, 60),
        ("MLP baseline (champsim-wp/)", r / "wp/w20000000_s60000000_b60_wp_wpcostnever", "MLP on wrong-path fork, WP on, WP misses never counted", WP_MACHINE, 20, 60),
        ("MLP baseline (champsim-wp/)", r / "wp_cwp_repro", "Correct Wrong Path paper reproduction", WP_MACHINE, None, None),
        ("MLP baseline (champsim-wp/)", r / "wp_verify2", "Wrong-path verification runs", WP_MACHINE, None, None),
        ("MLP baseline (champsim-wp/)", r / "wp_verify_v1_superseded", "Wrong-path verification (superseded)", WP_MACHINE, None, None),
        ("MLP baseline (champsim-wp/)", r / "wp_smoke", "Wrong-path smoke test", WP_MACHINE, None, None),
    ]
    return sets


# ---------------------------------------------------------------- parsing
def num(pat, s, cast=float, group=1):
    m = re.search(pat, s)
    return cast(m.group(group)) if m else None


def cache_line(s, cache, kind):
    m = re.search(r"(?:cpu0->)?" + cache + r"\s+" + kind + r"\s+ACCESS:\s+(\d+)\s+HIT:\s+(\d+)\s+MISS:\s+(\d+)", s)
    return tuple(map(int, m.groups())) if m else None


def parse(path):
    s = path.read_text(errors="replace")
    m = re.search(r"^CPU 0 cumulative IPC: ([\d.]+) instructions: (\d+) cycles: (\d+)(.*)$", s, re.M)
    if not m:
        return None
    o = {"ipc": float(m.group(1)), "instructions": int(m.group(2)), "cycles": int(m.group(3))}
    ins = o["instructions"]
    wp = re.search(r"wrong_path_insts: (\d+) wrong_path_insts_skipped: (\d+) wrong_path_insts_executed: (\d+)", m.group(4))
    if wp:
        o["wrong_path_insts"], o["wrong_path_skipped"], o["wrong_path_executed"] = map(int, wp.groups())
    o["branch_accuracy_pct"] = num(r"Branch Prediction Accuracy: ([\d.]+)%", s)
    o["branch_mpki"] = num(r"Branch Prediction Accuracy: [\d.]+% MPKI: ([\d.]+)", s)
    for kind in ("LOAD", "RFO", "WRITE", "TRANSLATION", "TOTAL"):
        c = cache_line(s, "LLC", kind)
        if c:
            a, h, mi = c
            o[f"llc_{kind.lower()}_access"], o[f"llc_{kind.lower()}_miss"] = a, mi
    if "llc_load_access" in o:
        o["llc_load_mpki"] = 1000 * o["llc_load_miss"] / ins
        o["llc_load_local_miss_rate_pct"] = 100 * o["llc_load_miss"] / max(1, o["llc_load_access"])
    dem = sum(o.get(f"llc_{k}_miss", 0) for k in ("load", "rfo", "translation"))
    o["llc_demand_mpki"] = 1000 * dem / ins if "llc_load_miss" in o else None
    if "llc_total_access" in o:
        o["llc_total_mpki"] = 1000 * o["llc_total_miss"] / ins
        o["llc_total_local_miss_rate_pct"] = 100 * o["llc_total_miss"] / max(1, o["llc_total_access"])
    o["llc_avg_miss_latency_cycles"] = num(r"(?:cpu0->)?LLC AVERAGE MISS LATENCY: ([\d.]+) cycles", s)
    for cache, key in (("cpu0_L1I", "l1i"), ("cpu0_L1D", "l1d"), ("cpu0_L2C", "l2c")):
        c = cache_line(s, cache, "LOAD")
        if c and c[0] > 0:
            o[f"{key}_load_mpki"] = 1000 * c[2] / ins
            o[f"{key}_load_local_miss_rate_pct"] = 100 * c[2] / c[0]
    # MLP cost: team repo "LLC MLP-COST demand fills: N average: X cycles"; baseline "MLP demand fills: N average mlp-cost: X cycles"
    mc = re.search(r"MLP-COST demand fills: (\d+) average: ([\d.]+)", s) or re.search(r"MLP demand fills: (\d+) average mlp-cost: ([\d.]+)", s)
    if mc:
        o["mlp_cost_fills"], o["avg_mlp_cost_cycles"] = int(mc.group(1)), float(mc.group(2))
    o["optgen_hit_rate_pct"] = num(r"OPTgen hit rate: ([\d.]+)%", s)
    for cls, key in (("data", "data"), ("ifetch", "code")):
        c = re.search(r"Hawkeye-class " + cls + r": demand hits (\d+) misses (\d+) fills predicted friendly (\d+) averse (\d+)", s)
        if c:
            h, mi, fr, av = map(int, c.groups())
            o[f"llc_{key}_demand_misses"] = mi
            o[f"{key}_fills_predicted_dont_keep_pct"] = 100 * av / max(1, fr + av)
    d = re.search(r"Hawkeye-cost: decisions (\d+) changed (\d+)", s)
    if d:
        o["cost_rule_decisions"], o["cost_rule_changed_victims"] = map(int, d.groups())
    v = re.search(r"average victim cost ([\d.]+) plain-Hawkeye victim cost ([\d.]+)", s)
    if v:
        o["victim_cost_level"], o["plain_hawkeye_victim_cost_level"] = map(float, v.groups())
    t = re.search(r"tier insertions cheap-friendly (\d+) expensive-averse (\d+)", s)
    if t:
        o["cheap_demoted_fills"] = int(t.group(1))
    g = re.search(r"final psel (\d+) of (\d+) follower victims Hawkeye-rule (\d+) cost-rule (\d+)", s)
    if g:
        ps, mx, hr, cr = map(int, g.groups())
        o["guard_final_counter"] = f"{ps}/{mx}"
        o["guard_cost_rule_share_pct"] = 100 * cr / max(1, hr + cr)
    sb = re.search(r"follower decisions using LIN: (\d+) / (\d+)", s)
    if sb:
        o["sbar_followers_using_lin_pct"] = 100 * int(sb.group(1)) / max(1, int(sb.group(2)))
    # settings actually used, from the log
    parts = []
    p = re.search(r"Hawkeye-cost parameters: (.*)", s)
    if p:
        parts.append(p.group(1).strip())
    p = re.search(r"Hawkeye-cost design: (.*)", s)
    if p:
        parts.append(p.group(1).strip())
    p = re.search(r"MLP-aware replacement: (.*)", s)
    if p:
        parts.append("MLP-aware " + p.group(1).strip())
    o["settings_in_log"] = " | ".join(parts)
    return o


def split_name(fname, folder):
    stem = fname[:-4]
    prefix = ""
    if folder.name == "m2" and "." in stem:
        prefix, stem = stem.split(".", 1)  # REF / B / C check tags
    if folder.name == "seeds" and stem.startswith("s_"):
        stem = stem[2:]
    if "." in stem:
        bench, variant = stem.rsplit(".", 1)
    elif "_" in stem and folder.name.startswith("wp_verify"):
        bench, variant = stem.rsplit("_", 1)
        if variant in ("always", "never", "squash", "cost0", "cost1") and "_" in bench:
            bench, pol = bench.rsplit("_", 1)
            variant = pol + "_" + variant
        elif variant in ("predict", "mispredict", "wp") and bench in ("branch", "branch_predict", "branch_mispredict"):
            pass
    else:
        bench, variant = stem, stem
    return bench, variant, prefix


def suite_of(bench):
    if bench[:1].isdigit():
        return "SPEC CPU2006"
    if bench.startswith(("synthetic", "syn_", "branch_", "group")):
        return "synthetic / check"
    return "server (CWP ARM trace)"


COLUMNS = ["simulator", "run_set", "machine", "warmup_M", "measured_M", "suite", "benchmark", "variant", "check_tag",
           "design_family", "design_description", "design_settings", "settings_in_log",
           "ipc", "ipc_vs_hawkeye_pct", "ipc_vs_lru_pct", "ipc_vs_base_pct", "instructions", "cycles",
           "llc_load_mpki", "llc_load_local_miss_rate_pct", "llc_demand_mpki", "llc_total_mpki", "llc_total_local_miss_rate_pct",
           "llc_avg_miss_latency_cycles", "avg_mlp_cost_cycles", "mlp_cost_fills",
           "llc_load_access", "llc_load_miss", "llc_rfo_miss", "llc_write_miss", "llc_translation_miss",
           "l1i_load_mpki", "l1d_load_mpki", "l2c_load_mpki", "l1i_load_local_miss_rate_pct", "l1d_load_local_miss_rate_pct",
           "branch_accuracy_pct", "branch_mpki", "optgen_hit_rate_pct",
           "llc_data_demand_misses", "llc_code_demand_misses", "data_fills_predicted_dont_keep_pct", "code_fills_predicted_dont_keep_pct",
           "cost_rule_decisions", "cost_rule_changed_victims", "victim_cost_level", "plain_hawkeye_victim_cost_level", "cheap_demoted_fills",
           "guard_final_counter", "guard_cost_rule_share_pct", "sbar_followers_using_lin_pct",
           "wrong_path_insts", "wrong_path_skipped", "wrong_path_executed", "log_file"]


def main():
    rows = []
    for simulator, folder, run_set, machine, wu, ms in team_sets() + baseline_sets():
        if not folder.is_dir():
            continue
        for f in sorted(folder.glob("*.txt")):
            if f.name in ("summary.txt",) or f.name.endswith("_jobs.txt"):
                continue
            o = parse(f)
            if not o:
                continue
            bench, variant, tag = split_name(f.name, folder)
            fam, desc, sett = legend_for(variant)
            row = {"simulator": simulator, "run_set": run_set, "machine": machine, "warmup_M": wu, "measured_M": ms,
                   "suite": suite_of(bench), "benchmark": bench, "variant": variant, "check_tag": tag,
                   "design_family": fam, "design_description": desc, "design_settings": sett,
                   "log_file": os.path.relpath(f, PROJECT), "_folder": str(folder)}
            row.update(o)
            rows.append(row)
    # relative IPC within the same folder and benchmark (full SPEC in m4 uses lru/hawkeye from m1)
    index = {}
    for r in rows:
        index[(r["_folder"], r["benchmark"], r["check_tag"], r["variant"])] = r["ipc"]
    m1 = str(REPO / "results/m1/flat_w50000000_s200000000")
    m4spec = str(REPO / "results/m4/flat_w50000000_s200000000")
    for r in rows:
        for ref, col in (("hawkeye", "ipc_vs_hawkeye_pct"), ("lru", "ipc_vs_lru_pct"), ("base", "ipc_vs_base_pct")):
            b = index.get((r["_folder"], r["benchmark"], r["check_tag"], ref))
            if b is None and r["_folder"] == m4spec and ref in ("hawkeye", "lru"):
                b = index.get((m1, r["benchmark"], "", ref))
            if b:
                r[col] = round(100 * (r["ipc"] / b - 1), 2)
    out = REPO / "results/all_runs.csv"
    with out.open("w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=COLUMNS, extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow({k: (round(v, 4) if isinstance(v, float) else v) for k, v in r.items()})
    with (REPO / "results/design_legend.csv").open("w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["variant", "design_family", "description", "settings"])
        for k, (fam, desc, sett) in LEGEND.items():
            w.writerow([k, fam, desc, sett])
    print(f"{len(rows)} runs -> {out.relative_to(REPO)}; {len(LEGEND)} designs -> results/design_legend.csv")
    unknown = sorted({r["variant"] for r in rows if legend_for(r["variant"])[0] == "Other / check run"})
    if unknown:
        print("variants without a legend entry:", ", ".join(unknown))


if __name__ == "__main__":
    main()
