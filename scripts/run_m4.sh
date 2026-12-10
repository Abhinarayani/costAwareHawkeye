#!/usr/bin/env bash
# Short ablation runs of the cost-aware Hawkeye design (M4): one run per (trace, variant).
#   scripts/run_m4.sh <flat|ddr|mlpm> <warmup> <sim> "<traces>" [variant ...]
# Traces: DPC-3 names (traces/<name>.champsimtrace.xz) or ChampSim-WP names (traces_wp/<name>.wp.trace.gz, --wp-trace).
# Variants (all on top of base = Hawkeye + instruction-fetch lines friendly):
#   lru, hawkeye             plain policies
#   base                     hawkeye_cost, CAH_IFETCH=friendly (code fix), no cost
#   s16                      base + 16K-entry predictor
#   cheap3 / exp6 / wmild    base + cheap friendly fill at RRPV 3 / expensive near-threshold averse fill at RRPV 6 /
#                            OPT-hit training weights 1,1.5,2
#   full                     s16 + cheap3 + exp6 + wmild;  fullrand / fullinv: same with random / inverted tiers
# Output: results/m4/<memory>_w<warmup>_s<sim>/<trace>.<variant>.txt; finished runs are skipped.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
MEM=$1 WARMUP=$2 SIM=$3 TRACES=$4
shift 4
VARIANTS=${*:-lru hawkeye base s16 cheap3 exp6 wmild full fullrand fullinv}
OUT="results/m4/${MEM}_w${WARMUP}_s${SIM}"
mkdir -p "$OUT"
LISO=220
[ "$MEM" = mlpm ] && LISO=444
FULL="CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3 CAH_EXP_RRPV=6 CAH_TRAIN_W=1,1.5,2"
env_for() {
  local b="CAH_LAMBDA_Q=0 CAH_IFETCH=friendly CAH_L_ISO=$LISO"
  case "$1" in
    lru | hawkeye) echo "" ;;
    base) echo "$b" ;;
    s16) echo "$b CAH_SHCT_BITS=14" ;;
    cheap3) echo "$b CAH_CHEAP_RRPV=3" ;;
    exp6) echo "$b CAH_EXP_RRPV=6" ;;
    wmild) echo "$b CAH_TRAIN_W=1,1.5,2" ;;
    full) echo "$b $FULL" ;;
    fullrand) echo "$b $FULL CAH_COST_MODE=random" ;;
    fullinv) echo "$b $FULL CAH_COST_MODE=inverted" ;;
    *) echo "unknown variant $1" >&2; return 1 ;;
  esac
}
jobs_list() {
  for t in $TRACES; do
    if [ -f "traces/$t.champsimtrace.xz" ]; then tf="traces/$t.champsimtrace.xz" fl=""; else tf="traces_wp/$t.wp.trace.gz" fl="--wp-trace"; fi
    for v in $VARIANTS; do
      log="$OUT/$t.$v.txt"
      grep -q "^CPU 0 cumulative IPC" "$log" 2>/dev/null && continue
      case "$v" in lru | hawkeye) bin="bin/champsim_cah_${MEM}_$v" ;; *) bin="bin/champsim_cah_${MEM}_hawkeye_cost" ;; esac
      echo "$(env_for "$v") $bin $fl -w $WARMUP -i $SIM $tf > $log 2>&1"
    done
  done
}
echo "$(jobs_list | wc -l) runs to do in $OUT"
jobs_list | xargs -P "$(nproc)" -I{} bash -c '{}' || true
echo M4DONE
