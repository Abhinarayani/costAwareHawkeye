#!/usr/bin/env python3
"""Offline checks on a CAH_DUMP stream (measured region, LLC demand accesses + measured miss costs).

1. Cost predictability: for each measured miss, predict its cost from
   (a) the same block's previous measured miss cost (what hawkeye_cost stores per line today),
   (b) the PC's running average (EWMA 1/4) of earlier misses (CARE-style per-PC cost),
   (c) the global running average.
   Report mean absolute error and the share predicted within 50 cycles; also cost concentration by PC.
2. Offline replacement on the recorded access stream (same sets x ways, no bypass, first 10% = warmup):
   LRU, Belady (fewest misses), and a greedy cost-weighted Belady (evict max next_distance / cost_of_next_access).
   Every access's cost-if-miss = its PC's average measured cost (the dump only has costs for real misses).
Usage: scripts/offline_cost_analysis.py <dump> <sets> <ways> <l_iso>
"""
import sys
from collections import defaultdict

path, SETS, WAYS, L_ISO = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4])

acc = []          # (block, pc, ifetch)
fills = []        # (block, pc, cycles, ifetch)
actual = {}       # access index of a real miss -> its measured cost (the next fill of that block)
pending = {}
for line in open(path):
    p = line.split()
    if p[0] == "A":
        b = int(p[1], 16)
        if p[3] == "0":
            pending[b] = len(acc)
        acc.append((b, int(p[2], 16), p[4] == "1"))
    elif p[0] == "F":
        b = int(p[1], 16)
        fills.append((b, int(p[2], 16), int(p[3]), p[4] == "1"))
        if b in pending:
            actual[pending.pop(b)] = int(p[3])

# ---- 1. predictability
last_line, pc_ewma = {}, {}
g_sum = g_n = 0
err = {"line": [], "pc": [], "global": []}
both = {"line": [], "pc": []}   # misses that have BOTH a line history and a PC history (fair comparison)
for blk, pc, c, _ in fills:
    if g_n:
        err["global"].append(abs(c - g_sum / g_n))
    lp = last_line.get(blk)
    pp = pc_ewma.get(pc)
    if lp is not None:
        err["line"].append(abs(c - lp))
    if pp is not None:
        err["pc"].append(abs(c - pp))
    if lp is not None and pp is not None:
        both["line"].append(abs(c - lp))
        both["pc"].append(abs(c - pp))
    last_line[blk] = c
    pc_ewma[pc] = c if pp is None else pp + (c - pp) / 4
    g_sum += c
    g_n += 1

def summ(v):
    if not v:
        return "n/a"
    v = sorted(v)
    return f"MAE {sum(v)/len(v):6.1f}  <50cyc {100*sum(x < 50 for x in v)/len(v):5.1f}%  n={len(v)}"

n = len(fills)
mean_cost = g_sum / max(g_n, 1)
print(f"misses with cost {n}, mean cost {mean_cost:.1f} cycles, accesses {len(acc)}")
print(f"  predict by same line's last cost : {summ(err['line'])}   (coverage {100*len(err['line'])/max(n,1):.0f}%)")
print(f"  predict by PC running average    : {summ(err['pc'])}   (coverage {100*len(err['pc'])/max(n,1):.0f}%)")
print(f"  predict by global average        : {summ(err['global'])}")
print(f"  same misses, both available      : line {summ(both['line'])} | pc {summ(both['pc'])}")

# concentration of total miss cost by PC
pc_tot = defaultdict(int)
for _, pc, c, _ in fills:
    pc_tot[pc] += c
tot = sum(pc_tot.values())
top = sorted(pc_tot.values(), reverse=True)
k1 = max(1, len(top) // 100)
print(f"  PCs {len(top)}; top 10 PCs {100*sum(top[:10])/tot:.0f}% of miss cost, top 1% ({k1}) {100*sum(top[:k1])/tot:.0f}%;"
      f" ifetch share {100*sum(c for *_, c, f in [(b, p, c, f) for b, p, c, f in fills] if f)/tot:.0f}%")
iso = sum(c for _, _, c, _ in fills if c >= 0.8 * L_ISO)
print(f"  share of miss cost in near-isolated misses (>= 0.8 L_iso): {100*iso/tot:.0f}%")

# ---- 2. offline replacement
pc_avg = defaultdict(lambda: mean_cost)
cnt = defaultdict(int)
for _, pc, c, _ in fills:
    cnt[pc] += 1
for pc in cnt:
    pc_avg[pc] = pc_tot[pc] / cnt[pc]
cost_pc = [max(1.0, pc_avg[pc]) for _, pc, _ in acc]
# actual: a real miss's own measured cost; other accesses (hits in the real run) fall back to the PC average
cost_act = [max(1.0, float(actual.get(i, cost_pc[i]))) for i in range(len(acc))]
print(f"  accesses with their own measured cost: {100*len(actual)/max(len(acc),1):.0f}%")
N = len(acc)
INF = float("inf")
nxt = [INF] * N
seen = {}
for i in range(N - 1, -1, -1):
    b = acc[i][0]
    nxt[i] = seen.get(b, INF)
    seen[b] = i
warm = N // 10

def simulate(policy, cost, alpha=1.0):
    sets = defaultdict(dict)  # set -> {block: (last_use, next_use_index)}
    misses = 0
    mcost = 0.0
    macts = 0.0
    for i, (b, pc, _) in enumerate(acc):
        s = sets[b % SETS]
        if b in s:
            s[b] = (i, nxt[i])
            continue
        if i >= warm:
            misses += 1
            mcost += cost_pc[i]
            macts += cost_act[i]
        if len(s) >= WAYS:
            if policy == "lru":
                v = min(s, key=lambda x: s[x][0])
            elif policy == "belady":
                v = max(s, key=lambda x: s[x][1])
            else:  # cost-weighted greedy: far reuse and cheap next miss go first
                def score(x):
                    j = s[x][1]
                    return INF if j == INF else (j - i) / cost[j] ** alpha
                v = max(s, key=score)
            del s[v]
        s[b] = (i, nxt[i])
    return misses, (mcost, macts)

runs = [("lru", "pc", 1), ("belady", "pc", 1)]
runs += [("costgreedy", c, a) for c in ("pc", "actual") for a in (0.5, 1.0, 2.0)]
res = {}
for p, c, a in runs:
    res[(p, c, a)] = simulate(p, cost_pc if c == "pc" else cost_act, a)
# report every policy's miss cost under BOTH cost views (the policy decides with its own view)
def total(policy_key, view):
    return res[policy_key][1] if policy_key[1] == view else None
lm = res[("lru", "pc", 1)][0]
bm, (bpc, bact) = res[("belady", "pc", 1)]
for k, (m, (cpc, cact)) in res.items():
    name = k[0] if k[0] != "costgreedy" else f"costgreedy[{k[1]},a={k[2]}]"
    print(f"  offline {name:26}: misses {100*(m/lm-1):+6.1f}% vs LRU, {100*(m/bm-1):+5.1f}% vs Belady | miss cost vs Belady: PC-avg view {100*(cpc/bpc-1):+5.1f}%, actual view {100*(cact/bact-1):+5.1f}%")
