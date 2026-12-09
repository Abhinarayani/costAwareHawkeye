#!/usr/bin/env bash
# Run every DPC-3 trace with every policy on the shared configuration.
#   scripts/run_cah.sh <flat|ddr> [warmup] [sim] [jobs] [policy ...]
#   defaults: warmup 50000000, sim 200000000, jobs = number of CPUs, policies lru hawkeye
# Output: results/m1/<memory>_w<warmup>_s<sim>/<trace>.<policy>.txt, then the summary (scripts/summarize_cah.py).
# Runs whose log already holds a finished result are skipped, so an interrupted sweep can simply be restarted.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
MEM=${1:?usage: scripts/run_cah.sh <flat|ddr> [warmup] [sim] [jobs] [policy ...]}
WARMUP=${2:-50000000}
SIM=${3:-200000000}
JOBS=${4:-$(nproc 2>/dev/null || sysctl -n hw.ncpu)}
shift $(( $# < 4 ? $# : 4 ))
POLICIES=${*:-lru hawkeye}
DIR="${TRACE_DIR:-$ROOT/traces}"
OUT="results/m1/${MEM}_w${WARMUP}_s${SIM}"
mkdir -p "$OUT"

for p in $POLICIES; do
  [ -x "bin/champsim_cah_${MEM}_${p}" ] || { echo "missing bin/champsim_cah_${MEM}_${p}: run scripts/build_cah.sh first"; exit 1; }
done

jobs_list() {
  awk '{sub(/\.champsimtrace\.xz$/, "", $2); print $2}' scripts/dpc3_traces.sha256 | while read -r t; do
    for p in $POLICIES; do
      log="$OUT/$t.$p.txt"
      grep -q "^CPU 0 cumulative IPC" "$log" 2>/dev/null && continue
      echo "bin/champsim_cah_${MEM}_${p} -w $WARMUP -i $SIM $DIR/$t.champsimtrace.xz > $log 2>&1"
    done
  done
}

N=$(jobs_list | wc -l)
echo "$N runs to do in $OUT with $JOBS parallel jobs"
jobs_list | xargs -P "$JOBS" -I{} bash -c '{}' || true
python3 scripts/summarize_cah.py "$OUT"
