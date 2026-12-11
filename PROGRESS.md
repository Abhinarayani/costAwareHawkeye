# Cost-aware Hawkeye: progress (as of Dec 11, 2026)

Branch `wp-traces`. Designs and their settings: `DESIGNS.md`. Full story with architecture: `docs/cost-aware-hawkeye-log.html`.
All runs: `results/all_runs.csv`, workbook `results/ECE752_cost_aware_hawkeye_results.xlsx`.

## Where we are

All planned full-length sweeps are done (no failed runs). Geomean IPC change vs plain Hawkeye:

| Design | Servers (14, MLP machine, 20M + 60M) | SPEC (12, M1 machine, 50M + 200M) |
|---|---:|---:|
| LRU | +4.7 | −7.1 |
| M3 (design 1, cost-aware branch) | +2.5 | +0.3 |
| M3 + 16K table | +11.2 | +0.3 |
| Code fix only (base) | +5.9 | 0.0 |
| cheap3 (cost at insertion, 2K) | +6.5 | +0.3 |
| s16 (16K table) | +8.5 | — |
| s16v (16K + code safety valve) | +10.3 | — |
| Lean (design 2) | +9.1 | **+0.4** |
| e123 with 2K table | +16.2 | −0.7 |
| e123ni (no cost at insertion) | +16.5 | −0.6 |
| e123nid (e123ni + dueling guard) | +16.4 | +0.2 |
| **e123 (design 3)** | **+19.6** | −0.6 |
| e123, random cost (control) | +12.3 | −1.0 |
| SBAR (MLP-aware, external baseline) | +15.6 | −3.7 |

Findings
- e123 is the best design on servers and beats SBAR; 7.3 points of its server gain come from cost information
  (vs the random-cost twin). It loses on streaming SPEC programs (lbm −9.2, soplex −5.1, libquantum −2.7, omnetpp −2.0)
  because its cost eviction keeps expensive lines that are not reused.
- The dueling guard removes most of those SPEC losses (e123nid: lbm −0.9, soplex −1.5, SPEC +0.2) while keeping the
  server gain of e123ni. Only libquantum (−2.9) still loses.
- Cost at insertion matters most on code-heavy servers: e123 vs e123ni, verilator +82.3 vs +33.1.
- The 16K table is worth about +3.4 points inside e123 and about +8.7 for M3 (code lines stop sharing predictor entries).
- MPKI and local miss rate follow IPC: e123 has the lowest server LLC MPKI (6.45) and miss rate (14.6 %).

## Next step (proposed, not started)

- Full-length **e123 + dueling guard (`e123d`)** on all 26 programs: keeps cost at insertion (the verilator gain) and
  should remove the SPEC losses as the guard did for e123ni. About 6 h at 16 jobs.
- Then final tables, the report write-up, and the design choice between e123d and e123nid.

## Open decisions

- `absolute.options` is tracked with a teammate's machine path; a fresh clone needs `rm absolute.options` before
  building. One-line fix in `scripts/build_cah.sh` not applied yet (needs team OK).
- Report framing (measurement + oracle bound, Hawkeye's server problems, cost inside Hawkeye, final design).
