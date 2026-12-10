#!/usr/bin/env python3
"""Generate one ChampSim configuration per (memory model, LLC policy) from the shared base cah_config.json.

Every generated file is the base with only these fields changed, so all binaries simulate the same machine:
  executable_name      champsim_cah_<memory>_<policy>
  LLC.replacement      <policy>
  physical_memory      tCAS / tRCD / tRP for the memory model (flat: as in the base; ddr: ChampSim default DDR timings)
The third variant, mlpm, is a different machine: the MLP-aware replacement paper's (Qureshi et al., ISCA 2006, Table 2),
as in the MLP baseline's champsim/mlp_config.json: 8-wide core, 16 KB L1s connected straight to a 1 MB 16-way LLC
(15 cycles, no L2), flat ~444-cycle memory; mispredict penalty 4 (gives the paper's 15-cycle minimum loop).

Usage: scripts/make_configs.py [policy ...]        (default: lru hawkeye hawkeye_cost mlp_aware)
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
    "mlpm": {"tCAS": 177, "tRCD": 0, "tRP": 0},
}

# Fields changed for the mlpm machine (dotted path into the configuration; ooo_cpu is the first core)
MLPM_MACHINE = {
    "ooo_cpu.fetch_width": 8, "ooo_cpu.decode_width": 8, "ooo_cpu.dispatch_width": 8, "ooo_cpu.execute_width": 8,
    "ooo_cpu.retire_width": 8, "ooo_cpu.lq_width": 4, "ooo_cpu.sq_width": 4, "ooo_cpu.register_file_size": 128,
    "ooo_cpu.mispredict_penalty": 4,
    "L1I.sets": 64, "L1I.lower_level": "LLC", "L1D.sets": 64, "L1D.lower_level": "LLC",
    "LLC.sets": 1024, "LLC.latency": 15,
}


def set_path(cfg, path, value):
    *parents, key = path.split(".")
    node = cfg
    for p in parents:
        node = node[p][0] if isinstance(node[p], list) else node[p]
    node[key] = value


def main():
    policies = sys.argv[1:] or ["lru", "hawkeye", "hawkeye_cost", "mlp_aware"]
    base = json.loads(BASE.read_text())
    OUT.mkdir(parents=True, exist_ok=True)
    for memory, timings in MEMORY.items():
        for policy in policies:
            cfg = copy.deepcopy(base)
            cfg["executable_name"] = f"champsim_cah_{memory}_{policy}"
            cfg["LLC"]["replacement"] = policy
            cfg["physical_memory"].update(timings)
            if memory == "mlpm":
                for path, value in MLPM_MACHINE.items():
                    set_path(cfg, path, value)
            path = OUT / f"{memory}_{policy}.json"
            path.write_text(json.dumps(cfg, indent=2) + "\n")
            print(path.relative_to(ROOT))


if __name__ == "__main__":
    main()
