#!/usr/bin/env python3
"""Generate one ChampSim configuration per (memory model, LLC policy) from the shared base cah_config.json.

Every generated file is the base with only these fields changed, so all binaries simulate the same machine:
  executable_name      champsim_cah_<memory>_<policy>
  LLC.replacement      <policy>
  physical_memory      tCAS / tRCD / tRP for the memory model (flat: as in the base; ddr: ChampSim default DDR timings)

Usage: scripts/make_configs.py [policy ...]        (default: lru hawkeye hawkeye_cost)
Output: configs/cah/<memory>_<policy>.json
"""
import copy
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = ROOT / "cah_config.json"
OUT = ROOT / "configs" / "cah"

# Memory models. flat: every access costs the same (tCAS = 80 DRAM cycles = 200 CPU cycles at DDR-3200 and 4 GHz);
# ddr: ChampSim's default DDR-3200 timings, latency depends on row-buffer state (sensitivity runs only)
MEMORY = {
    "flat": {"tCAS": 80, "tRCD": 0, "tRP": 0},
    "ddr": {"tCAS": 24, "tRCD": 24, "tRP": 24},
}


def main():
    policies = sys.argv[1:] or ["lru", "hawkeye", "hawkeye_cost"]
    base = json.loads(BASE.read_text())
    OUT.mkdir(parents=True, exist_ok=True)
    for memory, timings in MEMORY.items():
        for policy in policies:
            cfg = copy.deepcopy(base)
            cfg["executable_name"] = f"champsim_cah_{memory}_{policy}"
            cfg["LLC"]["replacement"] = policy
            cfg["physical_memory"].update(timings)
            path = OUT / f"{memory}_{policy}.json"
            path.write_text(json.dumps(cfg, indent=2) + "\n")
            print(path.relative_to(ROOT))


if __name__ == "__main__":
    main()
