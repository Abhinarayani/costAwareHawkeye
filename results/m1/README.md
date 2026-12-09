# M1: Shared machine configuration (tag m1-config)

All policies (LRU, Hawkeye, and later MLP-SBAR and cost-aware Hawkeye) are built from one base file, `cah_config.json`.
`scripts/make_configs.py` derives one file per (memory model, policy), changing only the executable name, the LLC
replacement policy and, for the DDR variant, the three DRAM timings. All binaries therefore simulate the same machine.

## Decisions (Dec 2026)

| Setting | Value | Source / reason |
|---|---|---|
| Option | C: Hawkeye paper hierarchy + 128-entry window + flat memory | Every key parameter from a paper; matches the design specification (2 MB LLC) |
| Core | 4-wide fetch/decode/dispatch/execute/retire, hashed perceptron | Hawkeye paper width; accurate predictor so front-end stalls do not mask memory stalls |
| Window | ROB 128, scheduler 128, LQ 128, SQ 128, **register file 256** | Both papers use a 128-entry window. Register file above the ROB so the ROB, not the register file, limits the window |
| L1I / L1D | 32 KB 4-way, **2 cycles**, 32 MSHRs | Hawkeye paper size. The paper's 1 cycle cannot be used: this ChampSim splits latency into fill = ceil(L/2) and tag check = L - fill, and a 0-cycle tag check gives the cache zero lookup bandwidth. 2 cycles is the MLP paper's L1 latency |
| L2 | 256 KB 8-way, 10 cycles, 32 MSHRs | Hawkeye paper |
| LLC | 2 MB 16-way (2,048 sets), 20 cycles, 32 MSHRs | Hawkeye paper; 32 MSHRs as in the MLP paper. Gives 32 Hawkeye sampled sets |
| MSHRs | 32 at L1D, L2, LLC | No upper level caps the number of overlapping LLC misses below the LLC's |
| Prefetchers | none | Both papers; design specification |
| Memory, primary (`flat`) | DDR-3200, 1 channel, 32 banks, tRP = tRCD = 0, **tCAS = 80** → 80 × 2.5 = **200 CPU cycles** | Hawkeye paper's 200-cycle memory; flat as in both papers, so a miss's cost reflects overlap, not row-buffer state |
| Memory, sensitivity (`ddr`) | tCAS = tRCD = tRP = 24 (ChampSim default) | Checks conclusions under row-buffer timing |
| Run length | 50M warmup + 200M measured | Hawkeye paper. DPC-3 traces hold 2,000M instructions (mcf counted); `scripts/trace_lengths.sh` checks all 12 |
| MLP-SBAR cost step (later step) | `MLP_BUCKET` = L_iso / 7.4 | Keeps the MLP paper's ratio (444 / 60), so all 8 cost levels are used |

## Scripts

| Script | Purpose |
|---|---|
| `scripts/make_configs.py [policy ...]` | Writes `configs/cah/<flat|ddr>_<policy>.json` (generated, not committed) |
| `scripts/build_cah.sh [policy ...]` | Builds `bin/champsim_cah_<flat|ddr>_<policy>` (uses `config.sh --join chain`: the default `product` join would merge all files into one machine) |
| `scripts/download_traces.sh` | Downloads and checksums the 12 DPC-3 traces (`scripts/dpc3_traces.sha256`) |
| `scripts/trace_lengths.sh [warmup] [sim]` | Instruction count of each trace vs. the run length → `results/m1/trace_lengths.txt` |
| `scripts/make_liso_trace.py`, `scripts/measure_liso.sh` | Dependent, never-overlapping misses → isolated-miss latency L_iso → `results/m1/liso.txt` |
| `scripts/run_cah.sh <flat|ddr> [warmup] [sim] [jobs] [policy ...]` | All traces × policies → `results/m1/<memory>_w<W>_s<S>/`, then the summary |
| `scripts/summarize_cah.py <dir>` | IPC, LLC load MPKI, change vs. LRU, geomean; flags missing runs and traces too short |

## Checks done before any run (on macOS, configure and compile only)

- The four generated configurations differ from the base only in executable name, LLC policy and (DDR) the three DRAM timings.
- All four binaries build; the generated machine description shows ROB 128, LQ/SQ 128, register file 256, width 4,
  L1 128 sets × 4 ways / 2 cycles, L2 512 × 8 / 10 cycles, LLC 2048 × 16 / 20 cycles, 32 MSHRs at L1D/L2/LLC,
  hashed perceptron, and DRAM tRP/tRCD/tCAS = 0/0/80 (flat) and 24/24/24 (ddr).
- 429.mcf holds 2,000,000,000 instructions (≥ 250M needed).
- `summarize_cah.py` tested on the M0 logs.

## Results

To be added: `trace_lengths.txt`, `liso.txt`, and the LRU / Hawkeye sweeps (`flat_w50000000_s200000000/`, then `ddr_...`).
