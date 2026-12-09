# Cost-aware Hawkeye: flat-memory sweep (M3-B)

**Run:** 2026-12-09 · 12 DPC-3 SPEC traces × 8 policies = 96 runs · 50M warmup + 200M measured instructions
**Code:** `M2_costAware/costAwareHawkeye` at commit `7d87f639` ("M3-B: Cost-aware victim rule in hawkeye_cost")
**Machine:** shared `cah_config.json` (see `results/m1/README.md`): 4-wide core, ROB 128, 2 MB 16-way LLC, no prefetchers,
flat memory (tCAS = 80 → 200 CPU cycles per miss)
**Wall time:** ~9 h on 16 jobs in parallel (slowest single run 4 h 14 min)

## Policies

| Name | What it is |
|---|---|
| `lru` | Baseline |
| `hawkeye` | Fixed Hawkeye (M0 fixes) |
| `hcN` | `hawkeye_cost` with `CAH_LAMBDA_Q=N`, cost = measured miss cost |
| `hc2rand` | λ = 2, cost replaced by random levels (control) |
| `hc2inv` | λ = 2, cost inverted (control) |

**Victim rule:** cache-averse lines (RRPV = max) are evicted first, exactly as in Hawkeye. Only when every line is cache-friendly, and
only in non-sampled sets, the victim is the line with the highest `4·RRPV − λ·cost`. Cost is the line's measured miss cost
quantized to 3 bits (`level = min(7, ⌊8·cycles / L_iso⌋)`, L_iso = 220). Sampled sets always use plain Hawkeye, so OPTgen training is unchanged.

## Headline (geomean IPC over 12 traces)

| Policy | vs LRU | vs Hawkeye |
|---|---:|---:|
| hawkeye | +7.6% | — |
| hc0 | +7.6% | +0.00% |
| hc1 | +7.8% | +0.19% |
| hc2 | +7.9% | +0.23% |
| hc3 | +8.0% | **+0.30%** |
| hc2rand | +7.8% | +0.11% |
| hc2inv | +7.6% | −0.05% |

- **Sanity:** hc0 matches Hawkeye on every trace (0% changed victims), so λ = 0 reproduces the base policy.
- **Ordering is right:** gain rises with λ, and measured (+0.23%) > random (+0.11%) > inverted (−0.05%) at λ = 2.
- **Effect is small:** hc2 changes 30–60% of victims on most traces but moves IPC by < 1%, so the alternative victims usually cost about the same.

## Where cost helped

| Trace | hc1 | hc2 | hc3 | hc2rand | hc2inv | Verdict |
|---|---:|---:|---:|---:|---:|---|
| 483.xalancbmk | +0.72 | +0.96 | +1.44 | +0.20 | −0.60 | **Clearest.** Monotone in λ, beats random by ~0.8 pt, inverted hurts |
| 482.sphinx3 | +0.65 | +1.26 | +1.62 | +0.86 | +0.09 | **Largest**, but random also gives +0.86, so only ~0.4 pt is due to cost |
| 429.mcf | +0.19 | +0.28 | +0.47 | 0.00 | −0.09 | Small but consistent; both controls ≤ 0 |
| 433.milc | +0.38 | +0.43 | +0.45 | +0.18 | +0.25 | Marginal; beats controls but flat in λ |

**Where it did not:** lbm gets worse with λ (hc3 −0.45%) while both controls are slightly positive; astar's controls (+0.40%) beat
measured cost; soplex and omnetpp help only at λ = 1; bzip2, leslie3d, GemsFDTD and libquantum stay within ±0.1%
(libquantum: the rule changes only ~10% of victims).

**Caveat:** where cost helped, LLC MPKI also fell (sphinx3 hc3 −2.0%, xalancbmk −0.8% vs Hawkeye), so part of the gain comes from
fewer misses rather than cheaper ones. Separating the two needs total stall cycles or average miss cost per trace.
Also, bzip2 and astar IPCs are printed to 4 significant digits, so differences there are resolved only to ~0.1%.

## Full tables

### IPC change vs Hawkeye (%)

| Trace | LRU IPC | Hawkeye IPC | Hawkeye vs LRU | hc0 | hc1 | hc2 | hc3 | hc2rand | hc2inv |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 401.bzip2 | 1.0020 | 1.0150 | +1.3% | +0.00 | +0.00 | -0.10 | -0.10 | -0.10 | -0.30 |
| 429.mcf | 0.0933 | 0.1075 | +15.2% | +0.00 | +0.19 | +0.28 | +0.47 | +0.00 | -0.09 |
| 433.milc | 0.4392 | 0.4461 | +1.6% | +0.00 | +0.38 | +0.43 | +0.45 | +0.18 | +0.25 |
| 437.leslie3d | 0.6455 | 0.6494 | +0.6% | +0.00 | +0.12 | -0.08 | -0.03 | +0.12 | +0.09 |
| 450.soplex | 0.2649 | 0.3062 | +15.6% | +0.00 | +0.26 | +0.13 | -0.07 | -0.13 | -0.20 |
| 459.GemsFDTD | 0.5408 | 0.5403 | -0.1% | +0.00 | +0.04 | +0.02 | +0.02 | +0.02 | +0.06 |
| 462.libquantum | 0.3741 | 0.4055 | +8.4% | +0.00 | +0.00 | -0.02 | -0.05 | -0.17 | -0.05 |
| 470.lbm | 0.4771 | 0.5364 | +12.4% | +0.00 | -0.15 | -0.37 | -0.45 | +0.09 | +0.06 |
| 471.omnetpp | 0.3155 | 0.3278 | +3.9% | +0.00 | +0.09 | +0.06 | -0.03 | -0.15 | -0.27 |
| 473.astar | 1.2200 | 1.2540 | +2.8% | +0.00 | +0.00 | +0.16 | +0.32 | +0.40 | +0.40 |
| 482.sphinx3 | 0.5341 | 0.6430 | +20.4% | +0.00 | +0.65 | +1.26 | +1.62 | +0.86 | +0.09 |
| 483.xalancbmk | 0.2224 | 0.2493 | +12.1% | +0.00 | +0.72 | +0.96 | +1.44 | +0.20 | -0.60 |

### LLC load MPKI change vs Hawkeye (%) — negative is better

| Trace | hc0 | hc1 | hc2 | hc3 | hc2rand | hc2inv |
|---|---:|---:|---:|---:|---:|---:|
| 401.bzip2 | +0.00 | +0.08 | -0.34 | -0.88 | +0.58 | +3.19 |
| 429.mcf | +0.00 | -0.10 | -0.25 | -0.37 | -0.02 | +0.04 |
| 433.milc | +0.00 | -0.15 | -0.31 | -0.36 | -0.10 | -0.18 |
| 437.leslie3d | +0.00 | -0.18 | +0.02 | +0.04 | -0.29 | -0.18 |
| 450.soplex | +0.00 | +0.04 | +0.10 | +0.52 | +0.04 | -0.07 |
| 459.GemsFDTD | +0.00 | -0.00 | -0.02 | -0.05 | -0.02 | -0.03 |
| 462.libquantum | +0.00 | +0.00 | -0.00 | -0.00 | -0.00 | -0.00 |
| 470.lbm | +0.00 | -0.00 | -0.00 | -0.00 | -0.00 | +0.00 |
| 471.omnetpp | +0.00 | -0.04 | +0.09 | +0.32 | +0.24 | +0.03 |
| 473.astar | +0.00 | +0.66 | -0.21 | -1.19 | -3.56 | -4.98 |
| 482.sphinx3 | +0.00 | -0.70 | -1.43 | -2.03 | -1.29 | -0.86 |
| 483.xalancbmk | +0.00 | -0.33 | -0.44 | -0.84 | -0.54 | -0.44 |

### MPKI and share of victims changed by the cost rule (%)

| Trace | LRU MPKI | Hawkeye MPKI | hc1 | hc2 | hc3 | hc2rand | hc2inv |
|---|---:|---:|---:|---:|---:|---:|---:|
| 401.bzip2 | 0.62 | 0.55 | 35.1 | 45.4 | 53.0 | 49.4 | 46.4 |
| 429.mcf | 66.88 | 55.49 | 36.5 | 49.8 | 57.9 | 56.6 | 49.9 |
| 433.milc | 16.93 | 16.84 | 36.2 | 46.7 | 55.3 | 54.6 | 36.1 |
| 437.leslie3d | 5.45 | 5.43 | 36.5 | 50.4 | 59.7 | 55.6 | 37.6 |
| 450.soplex | 24.90 | 19.95 | 47.7 | 58.6 | 66.5 | 59.8 | 51.5 |
| 459.GemsFDTD | 8.57 | 8.58 | 36.4 | 46.5 | 53.8 | 50.2 | 37.6 |
| 462.libquantum | 24.51 | 23.14 | 6.1 | 9.8 | 11.1 | 20.0 | 9.7 |
| 470.lbm | 7.11 | 7.11 | 31.3 | 48.3 | 55.8 | 55.6 | 31.1 |
| 471.omnetpp | 14.89 | 14.29 | 41.8 | 53.8 | 61.7 | 56.9 | 47.4 |
| 473.astar | 0.69 | 0.55 | 20.4 | 29.8 | 33.6 | 54.6 | 49.1 |
| 482.sphinx3 | 11.15 | 8.23 | 34.6 | 49.4 | 58.0 | 56.7 | 56.5 |
| 483.xalancbmk | 26.66 | 22.84 | 43.3 | 56.4 | 64.0 | 60.1 | 56.5 |

## Reproduce

```
cd M2_costAware/costAwareHawkeye
scripts/build_cah.sh
nohup scripts/run_cah.sh flat 50000000 200000000 "" lru hawkeye hc0 hc1 hc2 hc3 hc2rand hc2inv > results/m1/flat_run.log 2>&1 &
```
Raw logs: `<trace>.<policy>.txt` in this directory · machine-readable: `summary.csv` · console summary: `summary.txt`.

## Next steps

1. Same sweep on `ddr` memory (row-buffer timing) to check the conclusions hold.
2. Report stall cycles / average miss cost per trace to separate "cheaper misses" from "fewer misses".
3. Try a few random seeds (`CAH_SEED`) for hc2rand to see how noisy a ±0.1–0.4% difference is.
