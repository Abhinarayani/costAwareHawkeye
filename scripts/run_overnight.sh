#!/usr/bin/env bash
# One queue (16 parallel jobs, longest first) for the 2026-12-10 overnight runs:
#   1. full-length SPEC (flat, 50M + 200M): base lean leanr sbar   (lru, hawkeye: reuse results/m1/flat_w50000000_s200000000)
#   2. full-length server traces (mlpm, 20M + 60M): lru hawkeye base lean leanr sbar
#   3. short tuning / side-effect runs (10M + 30M) on the 7 test traces
set -euo pipefail
cd "$(dirname "$0")/.."
SPEC="429.mcf-184B 450.soplex-247B 483.xalancbmk-127B 471.omnetpp-188B 433.milc-127B 482.sphinx3-234B 470.lbm-1274B 462.libquantum-1343B 459.GemsFDTD-765B 437.leslie3d-134B 473.astar-153B 401.bzip2-38B"
WP=$(awk '{sub(/\.wp\.trace\.gz$/, "", $2); print $2}' scripts/wp_traces.sha256 | tr '\n' ' ')
SHORT_V="lean leanr leanc2 leanc2r leanc4 leanc4r leanf3 leanf3r leanf4 leanf4r leannosamp leannosampr wmildfix fullfix"
{
  LIST_ONLY=1 scripts/run_m4.sh flat 50000000 200000000 "$SPEC" base lean leanr sbar
  LIST_ONLY=1 scripts/run_m4.sh mlpm 20000000 60000000 "$WP" lru hawkeye base lean leanr sbar
  LIST_ONLY=1 scripts/run_m4.sh flat 10000000 30000000 "429.mcf-184B 483.xalancbmk-127B 482.sphinx3-234B 471.omnetpp-188B 470.lbm-1274B" $SHORT_V
  LIST_ONLY=1 scripts/run_m4.sh mlpm 10000000 30000000 "data-serving finagle-chirper" $SHORT_V
} > results/m4/overnight_jobs.txt
echo "$(date) $(wc -l < results/m4/overnight_jobs.txt) jobs"
xargs -P "$(nproc)" -I{} bash -c '{}' < results/m4/overnight_jobs.txt || true
echo "$(date) OVERNIGHTDONE"
