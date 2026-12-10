# Offline checks of the cost-aware Hawkeye plan (2026-12-09)

Streams: `CAH_DUMP` from hawkeye_cost λ=0 (Hawkeye), measured region 10M warmup + 30M instructions. SPEC on `flat`
(2048 sets × 16), server traces on `mlpm` with CAH_IFETCH=friendly (1024 × 16). Dumps were not kept (25–60 MB each);
regenerate with `CAH_LAMBDA_Q=0 CAH_DUMP=<file> bin/champsim_cah_<mem>_hawkeye_cost ...`.

| Files | Script | What |
|---|---|---|
| `an_<trace>.txt` | `scripts/offline_cost_analysis.py <dump> <sets> 16 <l_iso>` | Cost predictability (same line's last cost vs PC average vs global), cost concentration, offline LRU / Belady / cost-weighted greedy oracle |
| `mo_`, `mo2_`, `mo3_<trace>.txt` | `scripts/offline_hawkeye_model.py` (variant sets changed between runs; the script now holds all of them) | Hawkeye-like model: weighted training, tiered insertion, 16K predictor, combinations, random-tier controls |
| `seeds/` | — | mlpm 20M + 60M: hc2if vs hc2randif seeds 1–3 (noise of the random-cost control) |

l_iso: 220 (flat), 444 (mlpm). Tiers: cheap < 0.5 l_iso ≤ medium < 0.8 l_iso ≤ expensive (per-PC average cost).
