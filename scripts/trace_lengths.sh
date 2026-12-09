#!/usr/bin/env bash
# Count the instructions in each DPC-3 trace (decompressed bytes / 64-byte record) and compare with the run length.
#   scripts/trace_lengths.sh [warmup] [sim]        (default 50000000 200000000)
# ChampSim stops a run when its trace ends, so every trace must hold at least warmup + sim instructions.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DIR="${TRACE_DIR:-$ROOT/traces}"
NEED=$(( ${1:-50000000} + ${2:-200000000} ))
OUT="$ROOT/results/m1/trace_lengths.txt"
mkdir -p "$(dirname "$OUT")"
count() { echo "$1 $(( $(xz -dc "$DIR/$1.champsimtrace.xz" | wc -c) / 64 ))"; }
export -f count; export DIR
awk '{sub(/\.champsimtrace\.xz$/, "", $2); print $2}' "$ROOT/scripts/dpc3_traces.sha256" \
  | xargs -P "$(nproc 2>/dev/null || sysctl -n hw.ncpu)" -I{} bash -c 'count {}' | sort \
  | awk -v need=$NEED '{ printf "%-22s %12d  %s\n", $1, $2, ($2 >= need ? "ok" : "TOO SHORT (need " need ")") }' | tee "$OUT"
