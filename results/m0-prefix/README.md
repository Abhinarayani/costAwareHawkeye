# Results from the Hawkeye port before the fixes (tag m0-base)

mcf, 2M warmup + 10M measured, `hawkeye_config.json` / `lru_config.json`.

**Do not use the Hawkeye numbers.** The port at `m0-base` runs Hawkeye's update on every LLC miss at tag check
(out-of-range way, double training and aging) and can detrain more than once per eviction. Kept only as the
reference that commit A (counters only) must reproduce exactly: Hawkeye IPC 0.09311, 107,401,657 cycles.
