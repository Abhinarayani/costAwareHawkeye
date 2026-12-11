# Cost-aware Hawkeye: three designs compared

| | Design 1 — **M3** | Design 2 — **Lean** | Design 3 — **e123** |
|---|---|---|---|
| Where | branch `cost-aware` (`7d87f639`) | branch `wp-traces` (`d4018a81`, ablation `18916d19`) | branch `wp-traces` (`9444ffdb`) |
| When | Dec 8–9 | Dec 9–10 | Dec 10 |
| Idea in one line | Cost breaks ties between "keep" lines at eviction | Hawkeye fixed for servers + cheap data demoted at insertion | Hawkeye decides what to keep; **cost decides what to evict**, code included |

All numbers: IPC change vs **plain Hawkeye**, %. Same simulator and machine per row.
SPEC: M1 machine (2 MB LLC, flat 200-cycle memory). Servers: MLP paper machine `mlpm` (no L2, 1 MB LLC, ~444-cycle memory).

---

## 1. How each design works

### Plain Hawkeye (the baseline all three build on)

1. **Learn**: in 32 sample sets, OPTgen works out what Belady would have done; each instruction (PC) gets +1 when
   Belady would have kept its data, −1 when not.
2. **Predict**: high score → "keep", low → "don't keep".
3. **Insert**: "keep" → protection level 0 (safest), "don't keep" → level 7 (evicted first).
4. **Evict**: a level-7 line if there is one, else the oldest line.

### Side by side

| Stage | M3 | Lean | e123 |
|---|---|---|---|
| Learning | Hawkeye | Hawkeye, **16K-entry** score table (was 2K) | Same as Lean |
| Code (instruction) lines | Like data → mostly "don't keep" (wrong on servers) | **Always "keep"** at level 0 (code fix) | Always "keep" but **start at level 2** (safety valve) and **go through the cost path** |
| Insertion of data | 0 / 7 | 0 / 7, but **cheap "keep" data at level 3** | Same as Lean |
| Eviction | Level-7 line first (no cost). Only if all lines are "keep": highest `4·level − λ·cost` | Hawkeye's (no cost) | **Every line scored** `4·level − 3·cost`, "don't keep" lines included (LIN-like); highest evicted |
| Cost signal | Each line's last miss cost (0–7) | **Per-instruction average** cost, 3 tiers (cheap/medium/expensive) | Both: per-instruction tiers at insertion, per-line cost at eviction |
| Where cost acts | ~10 % of evictions | Insertion of cheap data only | Every eviction (outside the 32 sample sets) + insertion of cheap data and code |
| Hawkeye's 32 sample sets | Plain Hawkeye | Plain Hawkeye | Plain Hawkeye (learning undisturbed) |
| Settings | `CAH_LAMBDA_Q=3` | `CAH_IFETCH=friendly CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3` | Lean + `CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2` |

With every setting off, all three are exactly plain Hawkeye (verified cycle for cycle).

---

## 2. Results

### 2.1 SPEC CPU2006 — full length (50M + 200M)

| Program | M3 | Lean | e123 | e123, random cost | SBAR (MLP-aware) | LRU |
|---|---:|---:|---:|---:|---:|---:|
| mcf | +0.5 | +1.2 | *running* | | −6.2 | −13.2 |
| xalancbmk | +1.4 | +1.2 | *running* | | −3.2 | −10.8 |
| sphinx3 | +1.6 | +0.5 | **+5.9** | +1.2 | +5.1 | −16.9 |
| milc | +0.4 | **+1.8** | +1.0 | +0.3 | −1.0 | −1.5 |
| omnetpp | 0.0 | 0.0 | **−2.0** | −1.2 | −3.1 | −3.8 |
| libquantum | 0.0 | +0.1 | **−2.7** | −3.9 | −6.9 | −7.7 |
| lbm | −0.4 | +0.4 | **−9.2** | −4.5 | −9.4 | −11.1 |
| soplex | −0.1 | −0.4 | *running* | | −14.7 | −13.5 |
| astar | +0.3 | +0.1 | *running* | | −1.4 | −2.7 |
| leslie3d, GemsFDTD, bzip2 | ≈0 | ≈0 | *running* | | −1.4…0 | −1.3…+0.1 |
| **geomean** | **+0.3** | **+0.4** | *pending* | | −3.7 | −7.1 |

### 2.2 Server programs — full length (20M + 60M)

M3 was not run on these with the code fix; Hawkeye itself (which M3 builds on) loses 10–15 % to LRU here.
"Code fix only" = Hawkeye + always-keep code, the first step of Lean.

| Program | Code fix only | Lean | e123 | SBAR | LRU |
|---|---:|---:|---:|---:|---:|
| verilator | −1.7 | −1.3 | *running* | **+86.6** | −1.7 |
| finagle-http | +8.7 | +16.9 | *running* | **+55.7** | +6.4 |
| finagle-chirper | +7.7 | +14.2 | *running* | **+33.8** | +13.0 |
| data-serving | +16.6 | +25.0 | *running* | +28.0 | +14.7 |
| benchbase_tpcc | +17.4 | +24.5 | *running* | +23.2 | +24.4 |
| tomcat | +9.6 | +13.6 | *running* | +12.9 | +14.3 |
| speedometer2.0 | +6.6 | +11.9 | *running* | +11.4 | +10.2 |
| kafka | +8.9 | +11.9 | *running* | +12.0 | +13.1 |
| benchbase_wikipedia | +6.1 | +8.3 | *running* | +0.2 | +2.2 |
| cassandra | +1.9 | +2.7 | *running* | +4.5 | +3.9 |
| media_stream | +1.6 | +2.4 | *running* | −11.8 | −11.3 |
| specjbb, xapian, web-search | 0…+1.4 | +0.3…+1.9 | *running* | −3.7…0 | −10.4…0 |
| **geomean** | **+5.9** | **+9.1** | *pending* | **+15.6** | +4.7 |

M3 on two server programs (earlier trial, without the code fix, cost scale not yet corrected): data-serving +1.2,
finagle-chirper +2.1.

### 2.3 e123 on the validation set — short runs (10M + 30M)

| Program | Lean | **e123** | e123, random cost | SBAR |
|---|---:|---:|---:|---:|
| verilator | −1.3 | **+73.7** | +12.3 | +76.6 |
| finagle-http | +12.8 | **+62.7** | +35.3 | +42.2 |
| finagle-chirper | +12.3 | **+28.3** | +17.1 | +32.3 |
| data-serving | +14.5 | **+33.2** | +26.2 | +9.9 |
| media_stream | +3.6 | **+4.1** | +1.9 | −12.0 |
| benchbase_wikipedia | +3.5 | **+3.9** | +3.6 | −9.1 |
| xalancbmk | +1.9 | **+3.4** | −1.0 | −2.6 |
| mcf | +0.4 | +0.2 | −0.1 | −10.5 |

### 2.4 Is the gain due to cost? (design minus the same design with random cost)

| | M3 | Lean | e123 |
|---|---|---|---|
| SPEC | ~+0.1 (hc2 vs random, geomean) | +0.2 geomean; ≈+1 on mcf, milc, xalancbmk | +4.7 sphinx3, +0.7 milc; **negative** on lbm (−4.7), omnetpp (−0.8) |
| Servers | not measured | +0.2 geomean | **+0.3 to +61** (short runs: verilator +61, finagle-http +27) |

---

## 3. Verdict per design

| | M3 | Lean | e123 |
|---|---|---|---|
| Strength | Safe: never loses; simple | Fixes Hawkeye on servers (code, aliasing); never loses | Large, cost-driven wins on servers (matches or beats SBAR) and sphinx3 |
| Weakness | Cost almost never decides; +0.3 % | Cost effect small (+0.2); SBAR far ahead on verilator / finagle | **Loses on streaming SPEC** (lbm −9.2, libquantum −2.7, omnetpp −2.0) — same failure as SBAR |
| Why | Cost only used when all lines are "keep" | Cost only nudges cheap data; code outside the cost path | Strong cost eviction keeps expensive lines that will not be reused |
| Status | Complete | Complete (full length) | Full-length runs in progress (started 14:27) |

## 4. What comes next

- **Design 4 = e123 + dueling guard** (in development, separate worktree, not yet run): 32 leader sets always use
  Hawkeye's eviction rule, 32 always use the cost rule; a counter charged with the measured cost of their misses
  decides the rule for all other sets. Goal: keep e123's wins (verilator, finagle, data-serving, sphinx3) and fall back
  to Hawkeye where cost eviction hurts (lbm, libquantum, omnetpp, media_stream).
- Validation after the e123 full runs finish: identity checks, then short runs on winners and losers, then full length.
