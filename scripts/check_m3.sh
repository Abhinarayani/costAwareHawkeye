#!/usr/bin/env bash
# Milestone M3 checks (cost-aware Hawkeye, replacement/hawkeye_cost), on Linux, from the repository root:
#   scripts/check_m3.sh <EQ|ON> [trace]
# EQ  lambda_q = 0 must equal plain Hawkeye (specification V1): identical cycles and identical Hawkeye check/OPTgen
#     lines, cost rule used but never changes a victim; an out-of-range lambda_q is refused.
# ON  lambda_q = 1, 2, 3 (measured cost) and the controls lambda_q = 2 with random and inverted cost:
#     detraining only in sampled sets (V9), no pinning (V5), measured cost lowers the victims' cost; IPC vs Hawkeye.
# Short runs (2M warmup + 10M measured) on the flat-memory shared configuration. Output in results/m3/.
set -euo pipefail
cd "$(dirname "$0")/.."
STEP=${1:?usage: scripts/check_m3.sh <EQ|ON> [trace]}
TRACE=${2:-${TRACE_DIR:-traces}/429.mcf-184B.champsimtrace.xz}
OUT=results/m3
mkdir -p "$OUT"
echo "commit: $(git rev-parse --short HEAD) ($(git log -1 --format=%s))"
scripts/build_cah.sh hawkeye hawkeye_cost >/dev/null

fail=0
check() { if eval "$2"; then echo "PASS  $1"; else echo "FAIL  $1"; fail=1; fi; }
T=$(basename "$TRACE" .champsimtrace.xz)
log() { echo "$OUT/$T.$1.txt"; }
cycles() { grep -m1 "^CPU 0 cumulative IPC" "$1" | awk '{print $NF}'; }
ipc() { grep -m1 "^CPU 0 cumulative IPC" "$1" | awk '{print $5}'; }
misses() { awk '/cpu0->LLC (LOAD|RFO|TRANSLATION) / {s += $8} END {print s}' "$1"; }
field() { grep -m1 "^$2" "$1" | awk -v n="$3" '{print $n}'; } # field <log> <line prefix> <field number>

# run <label> <lambda_q> <mode>: hawkeye_cost with those parameters; label "hawkeye" runs plain Hawkeye
run() {
  if [ "$1" = hawkeye ]; then
    bin/champsim_cah_flat_hawkeye -w 2000000 -i 10000000 "$TRACE" > "$(log hawkeye)" 2>&1
  else
    CAH_LAMBDA_Q=$2 CAH_COST_MODE=$3 bin/champsim_cah_flat_hawkeye_cost -w 2000000 -i 10000000 "$TRACE" > "$(log "$1")" 2>&1
  fi
}

case "$STEP" in
  EQ)
    run hawkeye & run hc0 0 measured & wait
    H=$(log hawkeye); C=$(log hc0)
    echo "hawkeye cycles $(cycles "$H"), hc0 cycles $(cycles "$C")"
    check "hc0 runs with lambda_q 0, measured cost" 'grep -q "^Hawkeye-cost parameters: lambda_q 0 cost_mode measured" "$C"'
    check "hc0 cycles identical to hawkeye" '[ -n "$(cycles "$H")" ] && [ "$(cycles "$H")" = "$(cycles "$C")" ]'
    check "Hawkeye check and OPTgen lines identical" 'diff <(grep -E "^(Hawkeye check|OPTgen)" "$H") <(grep -E "^(Hawkeye check|OPTgen)" "$C") >/dev/null'
    dec=$(field "$C" "Hawkeye-cost: decisions" 3); chg=$(field "$C" "Hawkeye-cost: decisions" 5)
    echo "hc0: cost-rule decisions $dec, changed $chg"
    check "cost rule used (decisions > 0)" '[ "${dec:-0}" -gt 0 ]'
    check "cost rule never changes a victim at lambda_q 0" '[ "${chg:-1}" -eq 0 ]'
    meas=$(field "$C" "Hawkeye-cost: fills_measured" 3); m=$(misses "$C")
    echo "hc0: fills with measured cost $meas, LLC demand misses $m"
    check "measured-cost fills within 2% of LLC demand misses" "awk -v f=${meas:-0} -v m=${m:-0} 'BEGIN{exit !(m > 0 && f >= 0.98*m && f <= 1.02*m)}'"
    set +e
    msg=$(CAH_LAMBDA_Q=4 timeout 120 bin/champsim_cah_flat_hawkeye_cost -w 0 -i 1000 "$TRACE" 2>&1); rc=$?
    set -e
    check "lambda_q 4 refused (no pinning, V5)" '[ $rc -ne 0 ] && grep -q "CAH_LAMBDA_Q must be between 0 and 3" <<<"$msg"'
    ;;
  ON)
    H=$(log hawkeye)
    [ -f "$H" ] || { echo "FAIL  no $H: run scripts/check_m3.sh EQ first"; exit 1; }
    run hc1 1 measured & run hc2 2 measured & run hc3 3 measured & run hc2rand 2 random & run hc2inv 2 inverted & wait
    # total miss cost = demand fills x average MLP cost (cycles): what the cost rule tries to reduce
    tcost() { awk '/^LLC MLP-COST demand fills/ {printf "%.0f", $5 * $7}' "$1"; }
    printf "%-8s %8s %10s %12s %12s %10s %10s %12s %12s\n" policy IPC "vs hawk %" "LLC dmiss %" "miss cost %" "changed %" detrains "victim cost" "plain cost"
    printf "%-8s %8s %10s %12s %12s %10s %10s %12s %12s\n" hawkeye "$(ipc "$H")" "" "" "" "" "$(field "$H" "Hawkeye check: detrains" 4)" "" ""
    for p in hc1 hc2 hc3 hc2rand hc2inv; do
      L=$(log "$p")
      dec=$(field "$L" "Hawkeye-cost: decisions" 3); chg=$(field "$L" "Hawkeye-cost: decisions" 5)
      printf "%-8s %8s %10s %12s %12s %10s %10s %12s %12s\n" "$p" "$(ipc "$L")" \
        "$(awk -v a="$(ipc "$L")" -v b="$(ipc "$H")" 'BEGIN{printf "%+.2f", 100*(a/b-1)}')" \
        "$(awk -v a="$(misses "$L")" -v b="$(misses "$H")" 'BEGIN{printf "%+.2f", 100*(a/b-1)}')" \
        "$(awk -v a="$(tcost "$L")" -v b="$(tcost "$H")" 'BEGIN{printf "%+.2f", 100*(a/b-1)}')" \
        "$(awk -v c="${chg:-0}" -v d="${dec:-0}" 'BEGIN{printf "%.1f", (d > 0) ? 100*c/d : 0}')" \
        "$(field "$L" "Hawkeye check: detrains" 4)" \
        "$(field "$L" "Hawkeye-cost: average victim cost" 5)" "$(field "$L" "Hawkeye-cost: average victim cost" 9)"
    done
    for p in hc1 hc2 hc3 hc2rand hc2inv; do
      L=$(log "$p")
      lam=${p:2:1}; mode=measured; [[ $p == *rand ]] && mode=random; [[ $p == *inv ]] && mode=inverted
      check "$p finished with lambda_q $lam, $mode cost" '[ -n "$(cycles "$L")" ] && grep -q "^Hawkeye-cost parameters: lambda_q $lam cost_mode $mode" "$L"'
      det=$(field "$L" "Hawkeye check: detrains" 4); sef=$(field "$L" "Hawkeye check: sampled_evicting_fills" 4); dd=$(field "$L" "Hawkeye check: detrain_decisions" 4)
      check "$p detrains only in sampled sets (V9): $det <= $sef and <= $dd" '[ "$det" -le "$sef" ] && [ "$det" -le "$dd" ]'
      drop6=$(grep -m1 "^Hawkeye-cost: RRPV drop" "$L" | awk '{print $NF}')
      check "$p no victim 6 RRPV levels below the oldest line (V5)" '[ "${drop6:-1}" -eq 0 ]'
      chg=$(field "$L" "Hawkeye-cost: decisions" 5)
      check "$p cost rule changes some victims" '[ "${chg:-0}" -gt 0 ]'
      if [ "$mode" = measured ]; then
        vc=$(field "$L" "Hawkeye-cost: average victim cost" 5); pc=$(field "$L" "Hawkeye-cost: average victim cost" 9)
        check "$p evicts cheaper lines than plain Hawkeye ($vc < $pc)" "awk -v v=${vc:-9} -v p=${pc:-0} 'BEGIN{exit !(v < p)}'"
      fi
    done
    ;;
  *)
    echo "No checks defined for step $STEP"; fail=1
    ;;
esac
exit $fail
