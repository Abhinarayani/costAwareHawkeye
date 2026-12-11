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
#   lean                     s16 + cheap3 (the parts that worked);  leanr: same, cheap PCs replaced by hashed PCs at the
#                            same share (CAH_CHEAP_SELECT=random, the non-cost baseline)
#   leanc2 / leanc4          lean with cheap friendly fills at RRPV 2 / 4;  leanf3 / leanf4: cheap below 0.3 / 0.4 L_iso
#   leannosamp               lean, tiered insertion not applied in Hawkeye's sampled sets (CAH_TIER_SAMPLED=0)
#   wmildfix                 wmild with detraining weighted like training (CAH_DETRAIN_W=1), outside sampled-set tiers
#   fullfix                  full with CAH_TIER_SAMPLED=0 and CAH_DETRAIN_W=1
#   any lean* variant + "r"  (e.g. leanc2r): the same with CAH_CHEAP_SELECT=random
#   mlplru / sbar            MLP-aware replacement module (mlp_aware) as LRU (identity check) / SBAR (Qureshi ISCA'06)
#   E-series (design validation, all on top of lean; "r" = random-cost twin):
#   e1 / e1r                 code fills also take the cost path (CAH_TIER_IFETCH=1) / with CAH_CHEAP_SELECT=random
#   e2 / e2r                 eviction cost rule lambda 3 among all-friendly sets (M3 rule) / CAH_COST_MODE=random
#   e2all / e2allr           lambda 3 over every line, averse included (CAH_EVICT_ALL=1, LIN-like) / random cost
#   e3                       code safety valve: friendly code inserted at RRPV 2 (CAH_IFETCH_RRPV=2)
#   e123 / e123r             e1 + e2all + e3 / random cost
#   e123k2                   e123 with Hawkeye's 2K-entry predictor (no CAH_SHCT_BITS=14)
#   m3 / m3s16               design 1 (M3, cost-aware branch): lambda 3 tie-break, no code fix / same with 16K predictor
#   s16v                     s16 + code safety valve (CAH_IFETCH_RRPV=2): no cost anywhere
#   e123ni                   e123 without cost at insertion (no cheap-line demotion, code not in the cost path):
#                            16K table + cost eviction (lambda 3, every line) + code safety valve
#   e123nid                  e123ni with the dueling guard (CAH_DUEL=1)
#   e123d                    e123 with set dueling between Hawkeye's and the cost eviction rule (CAH_DUEL=1)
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
BUCKET=30 # MLP-aware cost bucket = L_iso / 7.4 (MLP paper ratio 444 / 60)
[ "$MEM" = mlpm ] && BUCKET=60
FULL="CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3 CAH_EXP_RRPV=6 CAH_TRAIN_W=1,1.5,2"
LEAN="CAH_SHCT_BITS=14 CAH_CHEAP_RRPV=3"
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
    lean) echo "$b $LEAN" ;;
    leanc2) echo "$b $LEAN CAH_CHEAP_RRPV=2" ;;
    leanc4) echo "$b $LEAN CAH_CHEAP_RRPV=4" ;;
    leanf3) echo "$b $LEAN CAH_CHEAP_FRAC=0.3" ;;
    leanf4) echo "$b $LEAN CAH_CHEAP_FRAC=0.4" ;;
    leannosamp) echo "$b $LEAN CAH_TIER_SAMPLED=0" ;;
    lean*r) echo "$(env_for "${1%r}") CAH_CHEAP_SELECT=random" ;;
    wmildfix) echo "$b CAH_TRAIN_W=1,1.5,2 CAH_DETRAIN_W=1" ;;
    fullfix) echo "$b $FULL CAH_TIER_SAMPLED=0 CAH_DETRAIN_W=1" ;;
    e1) echo "$b $LEAN CAH_TIER_IFETCH=1" ;;
    e1r) echo "$b $LEAN CAH_TIER_IFETCH=1 CAH_CHEAP_SELECT=random" ;;
    e2) echo "$b $LEAN CAH_LAMBDA_Q=3" ;;
    e2r) echo "$b $LEAN CAH_LAMBDA_Q=3 CAH_COST_MODE=random" ;;
    e2all) echo "$b $LEAN CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1" ;;
    e2allr) echo "$b $LEAN CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_COST_MODE=random" ;;
    e3) echo "$b $LEAN CAH_IFETCH_RRPV=2" ;;
    e123) echo "$b $LEAN CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2" ;;
    e123k2) echo "$b CAH_CHEAP_RRPV=3 CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2" ;;
    m3) echo "CAH_LAMBDA_Q=3 CAH_IFETCH=normal CAH_L_ISO=$LISO" ;;
    m3s16) echo "CAH_LAMBDA_Q=3 CAH_IFETCH=normal CAH_L_ISO=$LISO CAH_SHCT_BITS=14" ;;
    s16v) echo "$b CAH_SHCT_BITS=14 CAH_IFETCH_RRPV=2" ;;
    e123ni) echo "$b CAH_SHCT_BITS=14 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2" ;;
    e123nid) echo "$b CAH_SHCT_BITS=14 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2 CAH_DUEL=1" ;;
    e123d) echo "$b $LEAN CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2 CAH_DUEL=1" ;;
    e123r) echo "$b $LEAN CAH_TIER_IFETCH=1 CAH_LAMBDA_Q=3 CAH_EVICT_ALL=1 CAH_IFETCH_RRPV=2 CAH_COST_MODE=random" ;;
    mlplru) echo "MLP_POLICY=lru MLP_BUCKET=$BUCKET" ;;
    sbar) echo "MLP_POLICY=sbar MLP_BUCKET=$BUCKET" ;;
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
      case "$v" in
        lru | hawkeye) bin="bin/champsim_cah_${MEM}_$v" ;;
        mlplru | sbar) bin="bin/champsim_cah_${MEM}_mlp_aware" ;;
        *) bin="bin/champsim_cah_${MEM}_hawkeye_cost" ;;
      esac
      echo "$(env_for "$v") $bin $fl -w $WARMUP -i $SIM $tf > $log 2>&1"
    done
  done
}
# LIST_ONLY=1: print the commands (with the working directory) instead of running them, to merge several sets in one queue
if [ "${LIST_ONLY:-0}" = 1 ]; then
  jobs_list | sed "s|^|cd $ROOT \&\& |"
  exit 0
fi
echo "$(jobs_list | wc -l) runs to do in $OUT"
jobs_list | xargs -P "$(nproc)" -I{} bash -c '{}' || true
echo M4DONE
