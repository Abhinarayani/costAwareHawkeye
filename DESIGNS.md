# Cost-aware Hawkeye: versions

All designs are one replacement module, `replacement/hawkeye_cost/`, configured by environment variables
(documented in `hawkeye_cost_params.h`). Every switch defaults to off, so any commit from the guard commit on runs every
design below exactly; with all switches off the module is plain Hawkeye, cycle for cycle. The tags mark the commit at
which each design was first built and run. `scripts/run_m4.sh` sets the switches from the variant names below.

| Version | Tag | Variant name(s) | Settings (on top of defaults) | Full-length results |
|---|---|---|---|---|
| Plain Hawkeye | `m0-hawkeye-fixed` | `hawkeye` | (module `hawkeye`) | `results/m1/…`, `results/m4/mlpm_w20000000_s60000000/` |
| Design 1: M3 (eviction tie-break) | `design1-m3` | `hc3` (run_cah.sh), `m3` (run_m4.sh) | `CAH_LAMBDA_Q=3` (no code fix, 2K predictor) | SPEC: `results/m1/flat_w50000000_s200000000/`; servers: `results/m4/mlpm_w20000000_s60000000/` |
| Design 1 + 16K table | `design4-guard` | `m3s16` | `CAH_LAMBDA_Q=3 CAH_IFETCH=normal CAH_SHCT_BITS=14` | `results/m4/*` (full length) |
| Code fix only | `design2-lean` | `base` | `CAH_IFETCH=friendly` | `results/m4/*` |
| s16 (bigger table) | `design2-lean` | `s16` | base + `CAH_SHCT_BITS=14` | `results/m4/mlpm_w20000000_s60000000/` |
| Cost at insertion, 2K table | `design2-lean` | `cheap3` | base + `CAH_CHEAP_RRPV=3` | `results/m4/*` (full length) |
| Design 2: Lean | `design2-lean` | `lean` (random twin `leanr`) | base + `CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3` | `results/m4/*` |
| Design 3: e123 | `design3-e123` | `e123` (random twin `e123r`) | Lean + `CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2` | `results/m4/*` |
| e123 with the 2K table | `design3-e123` | `e123k2` | e123 without `CAH_SHCT_BITS=14` | `results/m4/*` (full length) |
| e123 without cost at insertion | `design3-e123` | `e123ni` | base + `CAH_SHCT_BITS=14 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2` | `results/m4/*` (full length) |
| s16 + code safety valve | `design3-e123` | `s16v` | base + `CAH_SHCT_BITS=14 CAH_IFETCH_RRPV=2` | servers, full length |
| Design 4: e123 + dueling guard | `design4-guard` | `e123d` | e123 + `CAH_DUEL=1` | short runs only (`results/m4/*_w10000000_s30000000/`) |
| e123ni + dueling guard | `design4-guard` | `e123nid` | e123ni + `CAH_DUEL=1` | `results/m4/*` (full length) |

Notes
- "base" is `hawkeye_cost` with `CAH_LAMBDA_Q=0 CAH_IFETCH=friendly`; `run_m4.sh` also sets `CAH_L_ISO` (220 on `flat`,
  444 on `mlpm`).
- Random-cost twins: `CAH_COST_MODE=random` (e123r) or `CAH_CHEAP_SELECT=random` (leanr).
- External baselines in the same simulator: `lru`, `sbar` (module `mlp_aware`, `MLP_POLICY=sbar`).
- Write-ups: `PROGRESS.md` (current status), `cost_summary.md` (Lean, plain language), `design_comparison.md`
  (designs 1–3, written mid-run), `docs/cost-aware-hawkeye-log.html` (full evolution, architecture, results, plan; also
  published as a private page).
- All runs in one table: `results/all_runs.csv` and `results/design_legend.csv` (`scripts/export_all_runs.py`), and the
  Excel workbook `results/ECE752_cost_aware_hawkeye_results.xlsx` with summaries and charts
  (`scripts/build_results_xlsx.py`, needs openpyxl).
