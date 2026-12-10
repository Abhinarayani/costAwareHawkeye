# Cost-aware Hawkeye: what we changed, explained simply

Branch `wp-traces` (only on this machine), built on top of the team branch `cost-aware`.
Everything new can be switched on or off. With everything off, the simulator behaves exactly like the old Hawkeye
(checked: same cycle count on mcf).

---

## 1. The problem in one paragraph

The last-level cache (LLC) is small, so it keeps throwing data out to make room. **Hawkeye** decides what to throw out
by learning which data will be used again soon. But Hawkeye treats every cache miss as equally bad, and they are not:

- **Cheap miss**: it happens at the same time as other misses, so their waiting overlaps. The processor hardly notices.
- **Expensive miss**: it happens alone. The processor sits idle for 200–450 cycles waiting for memory.

**Goal:** protect the data whose misses are expensive, and let the cheap data go first.

---

## 2. Words used in this document

| Word | Meaning |
|---|---|
| **Line** | One 64-byte block of data in the cache |
| **PC** | The address of the instruction that asked for the data (e.g. "the load at line 42 of the program") |
| **Protection level (RRPV)** | A number 0–7 on every line. **0 = safest**, **7 = thrown out first** |
| **Keep / don't keep** | Hawkeye's prediction for a PC: will its data be reused? (called *friendly* / *averse* in the code) |
| **Bélády (OPT)** | The perfect policy that knows the future. It gets the fewest possible misses |
| **OPTgen** | Hawkeye's helper that works out, for past accesses, what Bélády would have done |
| **Sample sets** | 32 of the cache's 2048 sets that Hawkeye watches closely to learn from |
| **Counter** | One score per PC (0–31). Above the middle → "keep", below → "don't keep" |
| **Miss cost** | How many cycles the processor actually lost to a miss (shared fairly when misses overlap) |

---

## 3. How plain Hawkeye works

Think of it as a **teacher (OPTgen)** and a **student (the predictor)**:

1. **Learning (training):** In the 32 sample sets, the teacher looks back and says, for each reused line, *"Bélády
   would have kept this"* or *"Bélády would have thrown this out."* The student adds **+1** or **−1** to the score of
   the PC that brought the line in.
2. **Predicting:** When new data arrives, the student checks that PC's score: high → **keep**, low → **don't keep**.
3. **Inserting:** "keep" data starts at **level 0** (safe), "don't keep" data starts at **level 7** (thrown out first).
4. **Aging:** every time new "keep" data comes in, the other lines get a little older (their level goes up by 1).
5. **Evicting:** when space is needed, throw out a level-7 line. If there is none, throw out the oldest line.
6. **Correcting (detraining):** in the sample sets, if Hawkeye had to throw out a "keep" line, that was a mistake,
   so that line's PC gets **−1**.

In short: a PC becomes "keep" if Bélády kept its data **more than half the time**.

---

## 4. What the old branch (`cost-aware`, M3) did

The old branch left steps 1–4 untouched and used cost in **only one place**: step 5, and only when *every* line in the
set was "keep" data. Then it threw out the **cheaper** of the oldest lines.

**Why it barely helped (+0.3 %):** in most cases there is already a level-7 line to throw out, so the cost rule
almost never got to decide (only about 1 in 10 evictions). And by then, Hawkeye had already decided everything
important without looking at cost.

---

## 5. What the new branch adds

```
 a miss happens ──► measure its cost ──► update that PC's average cost ──► PC is cheap / medium / expensive
                                                                                     │
                              ┌──────────────────────────────────────────────────────┤
                              ▼                                                      ▼
                    LEARNING (step 1)                                       INSERTING (step 3)
           expensive PCs need less reuse to be "keep"            cheap "keep" data starts less safe (level 3)
                                                                 expensive borderline data gets a little safety (level 6)

 Code (instruction) lines: always "keep"  ── this is the separate "code fix"
```

### 5.1 Code fix (not about cost, but needed)

- **Problem:** the cache holds program **code** as well as data. Hawkeye learns per PC, and for code the PC is the
  code itself, so every code line has its own barely-trained score. Hawkeye wrongly marked most code "don't keep" (68–89 %
  of code lines on two server programs) and ran 10–15 % *slower* than simple LRU.
- **Fix:** code lines are always treated as "keep".
- **Result:** +7–9 % over Hawkeye on server programs. Another paper (Garibaldi, ISCA 2025) found the same problem, so
  this is a fix we apply, not our main idea.

### 5.2 A cost score for every instruction (per-PC cost table)

- A table with one entry per instruction (16,384 entries).
- After every miss, that instruction's entry moves a quarter of the way toward the new miss's cost — a running
  average.
- Each instruction is then sorted into a group:
  - **cheap**: average below half the cost of a lonely miss (its misses usually overlap)
  - **expensive**: average above 80 % of a lonely miss (its misses usually stall the processor)
  - **medium**: in between, or not seen yet
- *Example:* a loop streaming through an array → cheap. Walking a linked list → expensive.
- **Why per instruction, not per line:** it predicted the next miss's cost better on 5 of 7 programs, it is available
  even for brand-new data, and just a few instructions cause most of the expensive misses.

### 5.3 Cost-based insertion — the main change (step 3)

New data no longer starts only at level 0 or 7. The starting level also depends on the cost group:

| Hawkeye says | cheap instruction | medium | expensive instruction |
|---|---|---|---|
| **keep** | **level 3** (was 0) | 0 | 0 |
| **don't keep** | 7 | 7 | **level 6** (was 7), but only if Hawkeye *almost* said "keep" |

- **Cheap "keep" data at level 3:** it is still kept, but when space is tight it leaves before other kept data.
  Losing it costs little, and the space goes to data whose misses really hurt.
- **Expensive "almost keep" data at level 6:** a small safety margin, because wrongly throwing it out costs a lot.
- This applies to **every** new piece of data, not just to rare eviction cases.

### 5.4 Cost-weighted learning (step 1)

- When the teacher says "Bélády would have kept this", the student now adds **more** for expensive PCs:
  +1 (cheap), +1.5 (medium), +2 (expensive). The "throw out" answer is still −1.
- So the bar to become "keep" changes:

  | Group | Becomes "keep" if Bélády kept its data more than… |
  |---|---|
  | cheap | 50 % of the time (same as before) |
  | medium | 40 % |
  | expensive | 33 % |

- *Example:* a linked-list load kept by Bélády 40 % of the time, each miss costing 200 cycles. Old Hawkeye: 40 < 50 →
  "don't keep". New: expensive, 40 > 33 → "keep".
- To allow the "+1.5" step, the score now counts in half-steps (internally doubled). With all weights set to 1 it is
  exactly the old Hawkeye (checked).

### 5.5 Bigger score table (not about cost)

- Hawkeye's score table had 2,048 entries, but server programs have 20,000–40,000 instructions, so many shared one
  entry and confused each other. We allow 16,384 entries. This gave +3–4 % on server programs.

---

## 6. How this changes Hawkeye's steps

| Hawkeye step (from section 3) | Changed? | How |
|---|---|---|
| 1. Learning | **Yes** | Expensive PCs get a bigger "+" (5.4). The "−" stays −1 |
| 2. Predicting | No | Same rule (just counted in half-steps) |
| 3. Inserting | **Yes** | Start level depends on cost group (5.3); code always "keep" (5.1) |
| 4. Aging | No | Same |
| 5. Evicting | No | Same (the old M3 cost tie-break is still there but switched off in these tests) |
| 6. Correcting (detraining) | **Not directly** | Same rule, same −1, but it now sees different lines (6.2) |
| Teacher (OPTgen) | No | Still works out plain Bélády; it never sees cost |

### 6.1 Learning, in short

Before: +1 if Bélády would have kept it, −1 if not. Now: **+1 / +1.5 / +2** depending on how expensive the
instruction's misses are, still −1 if not. Expensive data needs to be reused less often to be kept.

### 6.2 Correcting (detraining), in short

The correction rule itself is unchanged: "you threw out a 'keep' line in a sample set → that PC gets −1."
But because new data now starts at different levels **also inside the sample sets**, the corrections land on
different lines. Three side effects:

1. **Cheap data starts at level 3**, so it reaches the eviction point sooner, gets "corrected" more often, and
   cheap instructions drift towards "don't keep". This pushes cheap data out even more (probably fine).
2. **Expensive "almost keep" data starts at level 6**, which the correction rule mistakes for "keep" data. When it is
   thrown out, its instruction gets −1, moves away from "almost keep", and loses its safety margin. The rule switches
   itself off — a likely reason it showed no effect. *(Our explanation, not yet measured.)*
3. **With weighted learning**, an expensive instruction gains up to +2 but is corrected by only −1, so once it is
   "keep" it stays "keep" too long and clogs the cache — a likely reason weighted learning hurt two programs.
   *(Our explanation, not yet measured.)*

---

## 7. Results so far (short test runs)

Change in speed (IPC) compared with **Hawkeye + code fix**. Positive = faster.

| What we turned on | mcf | xalancbmk | sphinx3 | omnetpp | lbm | data-serving | finagle-chirper |
|---|---:|---:|---:|---:|---:|---:|---:|
| Code fix alone, vs plain Hawkeye | 0.0 | +0.2 | 0.0 | +0.1 | 0.0 | **+9.1** | **+6.7** |
| Bigger score table | 0.0 | −0.2 | −0.1 | 0.0 | 0.0 | +2.8 | +4.3 |
| **Cheap data at level 3** | **+0.4** | **+1.4** | **+0.4** | −0.6 | **+0.5** | **+1.9** | **+0.7** |
| Expensive data at level 6 | −0.1 | −0.2 | +0.1 | −0.8 | −0.1 | 0.0 | −0.2 |
| Weighted learning | −0.1 | −2.3 | −2.7 | +1.7 | 0.0 | −0.2 | +0.1 |
| Everything together | +0.4 | +1.0 | −1.8 | +0.6 | +0.5 | +5.0 | +5.4 |
| Everything, but **random** cost groups (check) | +0.6 | −1.2 | −0.1 | +0.6 | −0.7 | +7.0 | +4.6 |
| Everything, but **reversed** cost groups (check) | −0.2 | −1.9 | −1.8 | +0.8 | −1.5 | +5.6 | +4.2 |

How to read the two "check" rows: if real cost groups beat random and reversed ones, the gain really comes from cost.

**What we learned:**
- **Cheap data at level 3 is the part that works**: faster on 6 of 7 programs, up to +1.9 %.
- **Real cost beats random** on xalancbmk, lbm and finagle-chirper, so cost really helps there. On data-serving,
  random was even better, so there the gain is not from cost.
- **Expensive data at level 6 did nothing, and weighted learning hurt** two programs — the side effects in 6.2 are
  the likely reasons.
- **Over plain Hawkeye**, server programs got +12–15 % faster, but most of that comes from the code fix and the
  bigger score table, not from cost.
- These were short runs; differences under about 0.5 % may be noise.

**How much is possible at best?** An offline "perfect cost-aware" policy beat Bélády's total miss cost by 0–13 %
(most on finagle-chirper and xalancbmk, nothing on mcf). So cost can help, but only on some programs.

---

## 8. Next steps

1. Keep: code fix + bigger score table + cheap data at level 3. Drop the level-6 rule; drop or fix weighted learning.
2. Add a fair test: "demote random kept data" — cost has to beat it.
3. Try cheap data at levels 2 / 3 / 4 and stricter "cheap" cut-offs.
4. Avoid the side effects in 6.2: don't use the new start levels inside the 32 sample sets, or make the correction
   ignore level-6 data; if weighted learning stays, make corrections weighted too.
5. Long runs on all programs, compared with LRU, Hawkeye and MLP-aware replacement.

---

## Reference: settings and files

| Setting (environment variable) | Off (= old Hawkeye) | Tested value | What it does |
|---|---|---|---|
| `CAH_IFETCH` | normal | friendly | Code fix (5.1) |
| `CAH_SHCT_BITS` | 11 (2K entries) | 14 (16K) | Score table size (5.5) |
| `CAH_CHEAP_RRPV` | 0 | 3 | Start level of cheap "keep" data (5.3) |
| `CAH_EXP_RRPV`, `CAH_EXP_MARGIN` | 7, 4 | 6, 4 | Start level of expensive "almost keep" data, and how close counts as "almost" (5.3) |
| `CAH_TRAIN_W` | 1,1,1 | 1,1.5,2 | Learning "+" per group (5.4) |
| `CAH_CHEAP_FRAC`, `CAH_EXP_FRAC` | 0.5, 0.8 | same | Group cut-offs, as a fraction of a lonely miss's cost (`CAH_L_ISO`: 220 cycles on the M1 machine, 444 on the MLP machine) |
| `CAH_COST_MODE` | measured | random / inverted | The "check" rows in section 7 |
| `CAH_LAMBDA_Q` | 0 | 0 | Old M3 eviction tie-break (section 4) |

| Where | What |
|---|---|
| `replacement/hawkeye_cost/hawkeye_cost.cc/.h`, `hawkeye_cost_params.h` | The design: cost table, groups, insertion, weighted learning, statistics |
| `replacement/hawkeye_cost/cost_predictor.h` | The score table that counts in half-steps |
| `inc/cache.h`, `src/cache.cc` | Tells the policy whether a request is for code (needed by the code fix) |
| `inc/trace_instruction.h`, `inc/tracereader.h`, `src/tracereader.cc`, `inc/instruction.h`, `src/main.cc` | Reads the server-program traces (`--wp-trace`) |
| `scripts/make_configs.py` | Adds the `mlpm` machine (the MLP paper's machine) |
| `scripts/run_m4.sh` | Runs the tests in section 7; results in `results/m4/` |
| `scripts/offline_cost_analysis.py`, `scripts/offline_hawkeye_model.py` | Offline analysis; results in `results/offline/` |
