#!/usr/bin/env python3
"""Offline check of the cost-weighted Hawkeye plan on a CAH_DUMP stream.

A Hawkeye-like cache (same sets x ways, 3-bit RRPV, Hawkeye's insertion/aging/victim rules) driven by a per-PC
predictor whose input is the PC's OPT-hit rate p (from a Belady pass on the same stream, as OPTgen would learn it).
Plain Hawkeye's counter (+1 on OPT hit, -1 on OPT miss) settles friendly iff p > 1/2. With weight w on the increment it
settles friendly iff p > 1/(1+w). This tests the decision rules, not the learning dynamics (p is known per PC).

Variants (run(p, weighted, tiered, tiers, cheap_rrpv, exp_on, weights))
  plain           friendly iff p > 1/2
  weighted        friendly iff p > 1/(1+w), w = 1/2/3 for cheap/medium/expensive PCs (per-PC average cost)
  tiered          plain prediction; friendly+cheap inserted at RRPV 2, averse+expensive close to threshold at RRPV 6
  weighted+tiered both
  *_rand          same, PC cost tiers shuffled among PCs (control: same tier mix, no cost information)
  plain_16k       plain, but p shared per 16K-entry hash signature (alias check); plain uses Hawkeye's 2K signatures
Instruction-fetch lines are always friendly (code fix base). Reported: misses and total miss cost (per-PC avg cost).
Usage: scripts/offline_hawkeye_model.py <dump> <sets> <ways> <l_iso>
"""
import random
import sys
from collections import defaultdict

path, SETS, WAYS, L_ISO = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4])
MAXR = 7

acc, fills = [], []
for line in open(path):
    p = line.split()
    if p[0] == "A":
        acc.append((int(p[1], 16), int(p[2], 16), p[4] == "1"))
    elif p[0] == "F":
        fills.append((int(p[2], 16), int(p[3])))
N = len(acc)
warm = N // 10

tot, cnt = defaultdict(int), defaultdict(int)
for pc, c in fills:
    tot[pc] += c
    cnt[pc] += 1
gmean = sum(tot.values()) / max(1, sum(cnt.values()))
pc_cost = defaultdict(lambda: gmean, {pc: tot[pc] / cnt[pc] for pc in cnt})

def tier_of(c):
    return 0 if c < 0.5 * L_ISO else (2 if c >= 0.8 * L_ISO else 1)

pcs = sorted({pc for _, pc, _ in acc})
tier = {pc: tier_of(pc_cost[pc]) for pc in pcs}
rng = random.Random(1)
shuffled = list(tier.values())
rng.shuffle(shuffled)
tier_rand = dict(zip(pcs, shuffled))
acc_by_tier = defaultdict(int)
for _, pc, f in acc:
    if not f:
        acc_by_tier[tier[pc]] += 1
nd = sum(acc_by_tier.values()) or 1
print(f"accesses {N}, PCs {len(pcs)}, data accesses by PC tier cheap/medium/expensive: "
      + " / ".join(f"{100*acc_by_tier[t]/nd:.0f}%" for t in range(3)))

# next use and Belady labels: label[i] = OPT keeps block from access i until its next use
INF = float("inf")
nxt = [INF] * N
seen = {}
for i in range(N - 1, -1, -1):
    nxt[i] = seen.get(acc[i][0], INF)
    seen[acc[i][0]] = i
label = [False] * N
sets = defaultdict(dict)
bel_m = bel_c = 0
last = {}
for i, (b, pc, _) in enumerate(acc):
    s = sets[b % SETS]
    if b in s:
        label[last[b]] = True
    else:
        if i >= warm:
            bel_m += 1
            bel_c += pc_cost[pc]
        if len(s) >= WAYS:
            del s[max(s, key=lambda x: s[x])]
    s[b] = nxt[i]
    last[b] = i

def crc(x):
    for _ in range(32):
        x = (x >> 1) ^ 3988292384 if x & 1 else x >> 1
    return x
sig = {pc: crc(pc) for pc in pcs}

def rates(size):
    h, n = defaultdict(int), defaultdict(int)
    for i, (_, pc, f) in enumerate(acc):
        if nxt[i] == INF:
            continue  # never reused: OPTgen sees no interval; Hawkeye detrains these through evictions, ignored here
        k = sig[pc] % size
        h[k] += label[i]
        n[k] += 1
    return {pc: (h[sig[pc] % size] / n[sig[pc] % size]) if n[sig[pc] % size] else 0.0 for pc in pcs}

p2k, p16k = rates(2048), rates(16384)

def run(p, weighted, tiered, tiers, cheap_rrpv=2, exp_on=True, wts=(1, 2, 3)):
    sets = defaultdict(dict)  # block -> rrpv
    m = c = 0.0
    for i, (b, pc, f) in enumerate(acc):
        t = tiers[pc]
        thr = 1.0 / (1 + wts[t]) if weighted else 0.5
        friendly = f or p[pc] > thr
        s = sets[b % SETS]
        if b in s:
            s[b] = 0 if friendly else MAXR
            continue
        if i >= warm:
            m += 1
            c += pc_cost[pc]
        if len(s) >= WAYS:
            v = next((x for x in s if s[x] == MAXR), None)
            if v is None:
                v = max(s, key=lambda x: s[x])
            del s[v]
        if friendly:
            if not any(r == MAXR - 1 for r in s.values()):
                for x in s:
                    if s[x] < MAXR - 1:
                        s[x] += 1
            s[b] = cheap_rrpv if (tiered and not f and t == 0) else 0
        else:
            s[b] = MAXR - 1 if (tiered and exp_on and t == 2 and p[pc] > thr - 0.15) else MAXR
    return m, c

variants = {
    "plain (2K)": (p2k, False, False, tier),
    "plain_16k": (p16k, False, False, tier),
    "weighted strong (1,2,3)": (p2k, True, False, tier, 2, True, (1, 2, 3)),
    "weighted mild (1,1.5,2)": (p2k, True, False, tier, 2, True, (1, 1.5, 2)),
    "weighted exp-only (1,1,2)": (p2k, True, False, tier, 2, True, (1, 1, 2)),
    "weighted mild RAND": (p2k, True, False, tier_rand, 2, True, (1, 1.5, 2)),
    "tiered cheap->2 only": (p2k, False, True, tier, 2, False),
    "tiered cheap->3 only": (p2k, False, True, tier, 3, False),
    "tiered cheap->2 only RAND": (p2k, False, True, tier_rand, 2, False),
    "tiered exp->6 only": (p2k, False, True, tier, 0, True),
    "COMBO A: 16k+mild+cheap2+exp6": (p16k, True, True, tier, 2, True, (1, 1.5, 2)),
    "COMBO A RAND tiers": (p16k, True, True, tier_rand, 2, True, (1, 1.5, 2)),
    "COMBO B: 16k+mild+cheap3+exp6": (p16k, True, True, tier, 3, True, (1, 1.5, 2)),
    "COMBO B RAND tiers": (p16k, True, True, tier_rand, 3, True, (1, 1.5, 2)),
}
res = {k: run(*v) for k, v in variants.items()}
pm, pcst = res["plain (2K)"]
print(f"  Belady reference: misses {100*(bel_m/pm-1):+6.1f}%  miss cost {100*(bel_c/pcst-1):+6.1f}%  (vs plain model)")
for k, (m, c) in res.items():
    print(f"  {k:22}: misses {100*(m/pm-1):+6.1f}%  miss cost {100*(c/pcst-1):+6.1f}%  (vs plain model)")
