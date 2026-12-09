# M0 results: Hawkeye bug fixes verified (tag m0-hawkeye-fixed)

Run on Linux, configuration `hawkeye_config.json` / `lru_config.json` (ChampSim defaults, 2 MB 16-way LLC, no prefetch).
Per-run simulator logs were not copied here; only the two summaries below.

## results-m0-checks.txt: scripts/check_m0.sh for commits A-E (mcf, 2M warmup + 10M measured)

14 of 14 checks PASS.

| Commit | Result |
|---|---|
| A (counters only) | 107,401,657 cycles, identical to the pre-fix log; 875,463 miss-time update calls = fills (bug H1 on every miss); OPTgen hit rate 67%; 97% of sampled-set evictions friendly |
| B (fix H1) | IPC 0.09311 -> 0.1105 (+18.7%); OPTgen accesses 32,085 -> 18,693; hit rate 67% -> 45%; friendly evictions 97% -> 14% |
| C (fix H2) | Identical to B; find_victim calls exceed evicting fills by 1, so no fill was retried on this run: fix correct by inspection, not exercised |
| D (stats after warmup) | Identical cycles to C; statistics cleared at end of warmup |
| E (bounds checks, params header) | Identical cycles to C; no out-of-range access |

## lru-vs-hawkeye-summary.txt: fixed Hawkeye vs LRU (10M warmup + 50M measured)

| Trace | IPC | LLC load misses |
|---|---|---|
| mcf | +23.4% | -23.0% |
| sphinx3 | +11.9% | -17.0% |
| xalancbmk | +11.2% | -14.0% |
| omnetpp | +0.5% | +1.2% |
| Geomean IPC | +11.4% | |

Pass criterion (fewer misses than LRU on at least 3 of 4 traces) met. omnetpp to be rechecked in longer runs.
