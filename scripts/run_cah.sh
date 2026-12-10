#!/usr/bin/env bash
# Run every DPC-3 trace with every policy on the shared configuration.
#   scripts/run_cah.sh <flat|ddr> [warmup] [sim] [jobs] [policy ...]
#   defaults: warmup 50000000, sim 200000000, jobs = number of CPUs, policies lru hawkeye
# A policy is a binary name (lru, hawkeye, hawkeye_cost, ...) or a cost-aware variant hc<lambda_q>[rand|inv]:
#   hc2 = hawkeye_cost with CAH_LAMBDA_Q=2 (measured cost), hc2rand = random cost, hc2inv = inverted cost; lambda 0-3.
#   A trailing "if" adds CAH_IFETCH=friendly (instruction-fetch lines always cache-friendly), e.g. hc0if, hc3if, hc2randif.
# Memory/machine: flat, ddr (shared machine) or mlpm (MLP paper machine), see scripts/make_configs.py.
# Output: results/m1/<memory>_w<warmup>_s<sim>/<trace>.<policy>.txt, then the summary (scripts/summarize_cah.py).
# TRACE_SET=wp runs the 14 ChampSim-WP ARM traces (scripts/wp_traces.sha256, correct path only, --wp-trace) from
# traces_wp/ into results/wp/<memory>_w<warmup>_s<sim>/. TRACES="a b" limits a run to those traces.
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
TRACE_SET=${TRACE_SET:-dpc3}
case "$TRACE_SET" in
  dpc3) LIST=scripts/dpc3_traces.sha256 EXT=.champsimtrace.xz FLAGS="" DIR="${TRACE_DIR:-$ROOT/traces}" OUT="results/m1/${MEM}_w${WARMUP}_s${SIM}" ;;
  wp) LIST=scripts/wp_traces.sha256 EXT=.wp.trace.gz FLAGS="--wp-trace" DIR="${TRACE_DIR:-$ROOT/traces_wp}" OUT="results/wp/${MEM}_w${WARMUP}_s${SIM}" ;;
  *) echo "TRACE_SET must be dpc3 or wp" >&2; exit 1 ;;
esac
mkdir -p "$OUT"

# Command prefix for a policy token: environment settings + binary
command_for() {
  case "$1" in
    hc*)
      [[ "$1" =~ ^hc([0-3])(rand|inv)?(if)?$ ]] || { echo "bad policy '$1': use hc0..hc3, optionally + rand or inv, then optionally + if" >&2; return 1; }
      local mode=measured
      [ "${BASH_REMATCH[2]}" = rand ] && mode=random
      [ "${BASH_REMATCH[2]}" = inv ] && mode=inverted
      local ifetch=normal
      [ "${BASH_REMATCH[3]}" = if ] && ifetch=friendly
      local liso=220
      [ "$MEM" = mlpm ] && liso=444 # isolated-miss cost of the MLP machine (MLP baseline: 440-459 cycles)
      echo "CAH_LAMBDA_Q=${BASH_REMATCH[1]} CAH_COST_MODE=$mode CAH_IFETCH=$ifetch CAH_L_ISO=$liso bin/champsim_cah_${MEM}_hawkeye_cost" ;;
    *) echo "bin/champsim_cah_${MEM}_$1" ;;
  esac
}

for p in $POLICIES; do
  cmd=$(command_for "$p") || exit 1
  bin=${cmd##* }
  [ -x "$bin" ] || { echo "missing $bin: run scripts/build_cah.sh first"; exit 1; }
done

jobs_list() {
  awk -v ext="$EXT" '{sub(ext "$", "", $2); print $2}' "$LIST" | while read -r t; do
    [ -n "${TRACES:-}" ] && [[ " $TRACES " != *" $t "* ]] && continue
    for p in $POLICIES; do
      log="$OUT/$t.$p.txt"
      grep -q "^CPU 0 cumulative IPC" "$log" 2>/dev/null && continue
      echo "$(command_for "$p") $FLAGS -w $WARMUP -i $SIM $DIR/$t$EXT > $log 2>&1"
    done
  done
}

N=$(jobs_list | wc -l)
echo "$N runs to do in $OUT with $JOBS parallel jobs"
jobs_list | xargs -P "$JOBS" -I{} bash -c '{}' || true
python3 scripts/summarize_cah.py "$OUT"
