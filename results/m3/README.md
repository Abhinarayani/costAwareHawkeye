# M3: Cost-aware Hawkeye (`replacement/hawkeye_cost/`)

A copy of the fixed Hawkeye (M3-A, no behavior change) plus one change (M3-B): the choice among **friendly** lines
in **non-sampled** sets uses the MLP cost measured in M2.

## The rule

| Situation at eviction | Victim | Cost used? |
|---|---|---|
| Sampled set (32 sets) | Plain Hawkeye (and its detraining) | Never |
| Any line at RRPV 7 (averse) | Plain Hawkeye: first RRPV-7 way | Never |
| Non-sampled set, all lines friendly (RRPV 0–6) | Highest `4·RRPV − λq·cost`, ties to the last way | Yes |

- **Cost per line:** `min(7, floor(8 · cycles / L_iso))`, from the miss that brought the line in. The policy keeps its own array, set in `replacement_cache_fill` from `CACHE::last_fill_mlp_cost`.
- **Lines without a measured cost:** warmup, writeback and prefetch fills get `COST_DEFAULT` (level 4, close to mcf's average). They are counted separately so they can't pass for "cheap".
- **λq ≤ 3, enforced at start-up:** a line at RRPV 6 with cost 7 (score 24 − 21 = 3) is still evicted before one at RRPV 0 (score 0). So cost can reorder friendly lines but never pin one (V5).
- **λq = 0 gives exactly plain Hawkeye's victim.** The check is V1.
- **Not touched:** OPTgen, the sampler, the predictor, insertion RRPV, hit promotion, aging and detraining.

## Parameters (environment variables, printed at start in each log)

| Variable | Default | Meaning |
|---|---|---|
| `CAH_LAMBDA_Q` | 0 | Cost weight, 0–3 |
| `CAH_COST_MODE` | `measured` | `random` (uniform 0–7) and `inverted` (7 − level) are controls: any gain must come from the cost, not from reordering |
| `CAH_L_ISO` | 220 | Isolated-miss cost in cycles (M2 check C) |
| `CAH_COST_DEFAULT` | 4 | Level for lines without a measured cost |
| `CAH_SEED` | 1 | Random-number seed for `random` |

In `scripts/run_cah.sh`, the policy names `hc0`–`hc3` select λq. Add `rand` or `inv` for the controls, e.g. `hc2rand`.

## Statistics printed (measured phase)

`Hawkeye-cost:` lines report:
- fills with a measured or a default cost;
- the stored cost levels;
- evictions the rule decided, and how many differ from plain Hawkeye;
- the average cost of the evicted line vs. the line plain Hawkeye would have evicted;
- victims without a measured cost;
- how many RRPV levels below the oldest line each victim was.

## Checks (`scripts/check_m3.sh`, 2M + 10M on 429.mcf)

| Step | Checks |
|---|---|
| EQ | λq = 0 vs. `hawkeye`: identical cycles; identical `Hawkeye check` and `OPTgen` lines; rule used, 0 victims changed; measured-cost fills within 2% of LLC demand misses; λq = 4 refused |
| ON | λq = 1, 2, 3 and λq = 2 random / inverted: parameters as requested; detrains ≤ sampled evicting fills (V9); no victim 6 levels below the oldest (V5); victims changed > 0; measured cost evicts cheaper lines than plain Hawkeye. Prints IPC and LLC demand misses vs. Hawkeye |

## Results

To be added.
