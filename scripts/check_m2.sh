#!/usr/bin/env bash
# Milestone M2 checks (MLP cost meter), on Linux, from the repository root:
#   scripts/check_m2.sh <REF|A|B|C> [trace]
# REF  run at commit 970a906f (M1, no cost meter): reference cycles for LRU and Hawkeye
# A    cost meter from the MLP patch must be passive: cycles identical to REF for both policies
# B    LLC-only, measured-phase cost: still identical cycles; fills match LLC demand misses; average cost sane
# C    synthetic groups of k overlapping misses: cost(1) ~ LLC miss latency, k x cost(k) ~ cost(1) (+ bus time)
# Short runs (2M warmup + 10M measured) on the flat-memory shared configuration. Output in results/m2/.
set -euo pipefail
cd "$(dirname "$0")/.."
STEP=${1:?usage: scripts/check_m2.sh <REF|A|B|C> [trace]}
TRACE=${2:-${TRACE_DIR:-traces}/429.mcf-184B.champsimtrace.xz}
OUT=results/m2
mkdir -p "$OUT"
echo "commit: $(git rev-parse --short HEAD) ($(git log -1 --format=%s))"
scripts/build_cah.sh lru hawkeye >/dev/null

fail=0
check() { if eval "$2"; then echo "PASS  $1"; else echo "FAIL  $1"; fail=1; fi; }
cycles() { grep -m1 "^CPU 0 cumulative IPC" "$1" | awk '{print $NF}'; }
T=$(basename "$TRACE" .champsimtrace.xz)

run_pair() {
  for p in lru hawkeye; do
    bin/champsim_cah_flat_$p -w 2000000 -i 10000000 "$TRACE" > "$OUT/$STEP.$T.$p.txt" 2>&1 &
  done
  wait
  for p in lru hawkeye; do echo "$p cycles: $(cycles "$OUT/$STEP.$T.$p.txt")"; done
}

case "$STEP" in
  REF)
    run_pair
    for p in lru hawkeye; do check "$p run finished" '[ -n "$(cycles "$OUT/REF.$T.$p.txt")" ]'; done
    ;;
  A)
    run_pair
    for p in lru hawkeye; do
      ref="$OUT/REF.$T.$p.txt"
      if [ -f "$ref" ]; then
        check "$p cycles identical to REF ($(cycles "$ref"))" '[ "$(cycles "$OUT/$STEP.$T.$p.txt")" = "$(cycles "$ref")" ]'
      else
        echo "FAIL  no reference log $ref: run scripts/check_m2.sh REF at commit 970a906f first"; fail=1
      fi
    done
    ;;
  B)
    run_pair
    for p in lru hawkeye; do
      log="$OUT/$STEP.$T.$p.txt"; ref="$OUT/REF.$T.$p.txt"
      if [ -f "$ref" ]; then
        check "$p cycles identical to REF ($(cycles "$ref"))" '[ "$(cycles "$log")" = "$(cycles "$ref")" ]'
      else
        echo "FAIL  no reference log $ref: run scripts/check_m2.sh REF at commit 970a906f first"; fail=1
      fi
      fills=$(awk '/^LLC MLP-COST demand fills/ {print $5}' "$log")
      avg=$(awk '/^LLC MLP-COST demand fills/ {print $7}' "$log")
      misses=$(awk '/cpu0->LLC (LOAD|RFO|TRANSLATION) / {s += $8} END {print s}' "$log")
      echo "$p: cost-meter fills $fills, LLC demand misses $misses, average cost $avg cycles"
      check "$p cost statistics printed for the LLC only" '[ "$(grep -c "MLP-COST demand fills" "$log")" = 1 ]'
      check "$p demand fills within 2% of LLC demand misses" "awk -v f=${fills:-0} -v m=${misses:-0} 'BEGIN{exit !(m > 0 && f >= 0.98*m && f <= 1.02*m)}'"
      check "$p average cost between 10 and 1000 cycles" "awk -v a=${avg:-0} 'BEGIN{exit !(a >= 10 && a <= 1000)}'"
    done
    ;;
  C)
    for k in 1 2 4 8; do
      tr="synthetic/group$k.champsimtrace.xz"
      [ -f "$tr" ] || python3 scripts/make_liso_trace.py "$tr" 20000 $k >/dev/null
      bin/champsim_cah_flat_lru -w 200000 -i 3000000 "$tr" > "$OUT/C.group$k.lru.txt" 2>&1 &
    done
    wait
    avg() { awk '/^LLC MLP-COST demand fills/ {print $7}' "$OUT/C.group$1.lru.txt"; }
    c1=$(avg 1)
    lat1=$(awk '/cpu0->LLC AVERAGE MISS LATENCY/ {print $(NF-1)}' "$OUT/C.group1.lru.txt")
    echo "k=1: average cost $c1, LLC average miss latency $lat1"
    check "k=1 cost within 10% of the LLC miss latency" "awk -v c=${c1:-0} -v l=${lat1:-0} 'BEGIN{exit !(l > 0 && c >= 0.9*l && c <= 1.1*l)}'"
    for k in 2 4 8; do
      ck=$(avg $k)
      echo "k=$k: average cost $ck, k x cost $(awk -v c=${ck:-0} -v k=$k 'BEGIN{printf "%.1f", c*k}')"
      check "k=$k: cost(1) <= k x cost(k) <= cost(1) + 20(k-1)" "awk -v c=${ck:-0} -v c1=${c1:-0} -v k=$k 'BEGIN{exit !(c1 > 0 && c*k >= 0.97*c1 && c*k <= c1 + 20*(k-1))}'"
    done
    ;;
  *)
    echo "No checks defined for step $STEP"; fail=1
    ;;
esac
exit $fail
