#!/usr/bin/env bash
# Milestone M0 checks: run after each Hawkeye-fix commit, on Linux, from the repository root.
#   scripts/check_m0.sh <A|B|C|D|E> [trace]
# Builds champsim_hawkeye from hawkeye_config.json, runs 2M warmup + 10M measured instructions (the same run as
# results/m0-prefix/hawkeye_mcf.log), and checks the expectations for that commit. Output goes to results/m0/.
# Note: ./config.sh rewrites the tracked generated files (_configuration.mk, *.options); do not commit those changes.
set -euo pipefail

STEP=${1:?usage: scripts/check_m0.sh <A|B|C|D|E> [trace]}
TRACE=${2:-traces/429.mcf-184B.champsimtrace.xz}
WARMUP=2000000
SIM=10000000
OUT=results/m0
mkdir -p "$OUT"
LOG="$OUT/$STEP.$(basename "$TRACE" .champsimtrace.xz).hawkeye.txt"

echo "commit: $(git rev-parse --short HEAD) ($(git log -1 --format=%s))"
./config.sh hawkeye_config.json >/dev/null
make -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" >/dev/null
bin/champsim_hawkeye -w $WARMUP -i $SIM "$TRACE" >"$LOG" 2>&1
echo "log: $LOG"

val() { grep -m1 "Hawkeye check: $1 " "$LOG" | awk '{print $NF}'; }
cycles=$(grep -m1 "^CPU 0 cumulative IPC" "$LOG" | awk '{print $NF}')
ipc=$(grep -m1 "^CPU 0 cumulative IPC" "$LOG" | awk '{print $5}')
optgen_acc=$(grep -m1 "OPTgen accesses" "$LOG" | awk '{print $NF}')
optgen_rate=$(grep -m1 "OPTgen hit rate" "$LOG" | awk '{print $NF}')

echo "IPC $ipc  cycles $cycles  OPTgen accesses $optgen_acc  OPTgen hit rate $optgen_rate"
for k in sampled_sets miss_tagcheck_calls find_victim_calls detrain_decisions detrains fills evicting_fills sampled_evicting_fills; do
  printf '  %-24s %s\n' "$k" "$(val $k)"
done

fail=0
check() { if eval "$2"; then echo "PASS  $1"; else echo "FAIL  $1"; fail=1; fi; }

case "$STEP" in
  A)
    # Counters only: the run must be identical to the pre-fix log
    if [ "$TRACE" = traces/429.mcf-184B.champsimtrace.xz ]; then
      check "cycles identical to pre-fix log (107401657)" '[ "$cycles" = 107401657 ]'
    fi
    check "sampled sets = 32" '[ "$(val sampled_sets)" = 32 ]'
    check "bug H1 visible: miss-time update calls > 0" '[ "$(val miss_tagcheck_calls)" -gt 0 ]'
    check "bug H2 measured: find_victim calls >= evicting fills" '[ "$(val find_victim_calls)" -ge "$(val evicting_fills)" ]'
    ;;
  B)
    # H1 fixed: miss-time calls still arrive but are ignored, so OPTgen sees each access once
    check "miss-time calls arrive and are ignored (> 0)" '[ "$(val miss_tagcheck_calls)" -gt 0 ]'
    if [ "$TRACE" = traces/429.mcf-184B.champsimtrace.xz ]; then
      check "OPTgen accesses about one per sampled access (14000-20000; was 32085)" '[ "$optgen_acc" -ge 14000 ] && [ "$optgen_acc" -le 20000 ]'
      check "results differ from the pre-fix run (fix took effect)" '[ "$cycles" != 107401657 ]'
    fi
    ;;
  C)
    # H2 fixed: at most one detrain per real eviction in a sampled set
    check "detrains <= evicting fills in sampled sets" '[ "$(val detrains)" -le "$(val sampled_evicting_fills)" ]'
    check "detrains <= detrain decisions (retried fills no longer detrain again)" '[ "$(val detrains)" -le "$(val detrain_decisions)" ]'
    check "detraining still happens (> 0)" '[ "$(val detrains)" -gt 0 ]'
    ;;
  D|E)
    # Statistics/robustness only: the run must be identical to commit C's run on the same trace
    REF="$OUT/C.$(basename "$TRACE" .champsimtrace.xz).hawkeye.txt"
    if [ -f "$REF" ]; then
      ref_cycles=$(grep -m1 "^CPU 0 cumulative IPC" "$REF" | awk '{print $NF}')
      check "cycles identical to commit C ($ref_cycles)" '[ "$cycles" = "$ref_cycles" ]'
    else
      echo "FAIL  no commit C log at $REF: run scripts/check_m0.sh C first"; fail=1
    fi
    check "statistics cleared at end of warmup" 'grep -q "cleared at end of warmup: yes" "$LOG"'
    ;;
  *)
    echo "No automatic checks defined yet for step $STEP; compare the numbers above with the plan."
    ;;
esac

exit $fail
