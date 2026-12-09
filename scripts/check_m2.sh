#!/usr/bin/env bash
# Milestone M2 checks (MLP cost meter), on Linux, from the repository root:
#   scripts/check_m2.sh <REF|A|B|C> [trace]
# REF  run at commit 970a906f (M1, no cost meter): reference cycles for LRU and Hawkeye
# A, B the cost meter must be passive: cycles identical to REF for both policies
# C    synthetic overlap traces: cost of k overlapping misses ~ cost of an isolated miss / k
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
  *)
    echo "No checks defined for step $STEP"; fail=1
    ;;
esac
exit $fail
