#!/usr/bin/env bash
# Count the instructions in each DPC-3 trace (decompressed bytes / 64-byte record) and compare with the run length.
#   scripts/trace_lengths.sh [warmup] [sim]        (default 50000000 200000000)
# ChampSim stops a run when its trace ends, so every trace must hold at least warmup + sim instructions.
# TRACE_SET=spec2006 (default) or spec2017 picks the trace list (scripts/trace_set.sh). Output:
# results/m3_final/trace_lengths.txt (spec2006) or results/m3_final/trace_lengths_spec2017.txt (spec2017).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DIR="${TRACE_DIR:-$ROOT/traces}"
source "$ROOT/scripts/trace_set.sh"
NEED=$(( ${1:-50000000} + ${2:-200000000} ))
if [ "$SET" = spec2006 ]; then OUT="$ROOT/results/m3_final/trace_lengths.txt"; else OUT="$ROOT/results/m3_final/trace_lengths_$SET.txt"; fi
mkdir -p "$(dirname "$OUT")"
count() { echo "$1 $(( $(xz -dc "$DIR/$1.champsimtrace.xz" | wc -c) / 64 ))"; }
export -f count; export DIR
awk '{sub(/\.champsimtrace\.xz$/, "", $2); print $2}' "$SUMS" \
  | xargs -P "$(nproc 2>/dev/null || sysctl -n hw.ncpu)" -I{} bash -c 'count {}' | sort \
  | awk -v need=$NEED '{ printf "%-22s %12d  %s\n", $1, $2, ($2 >= need ? "ok" : "TOO SHORT (need " need ")") }' | tee "$OUT"
