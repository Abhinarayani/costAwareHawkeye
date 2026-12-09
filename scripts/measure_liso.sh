#!/usr/bin/env bash
# Measure the isolated-miss latency L_iso on the shared configuration (flat memory, LRU).
#   scripts/measure_liso.sh
# Runs bin/champsim_cah_flat_lru on a trace of dependent, never-overlapping misses and reports the LLC's average miss
# latency (time from LLC miss to fill), which is what a miss's MLP cost accumulates when nothing overlaps it.
set -euo pipefail
cd "$(dirname "$0")/.."
TRACE=synthetic/isolated.champsimtrace.xz
[ -f "$TRACE" ] || python3 scripts/make_liso_trace.py "$TRACE" 20000
OUT=results/m1/liso.txt
mkdir -p results/m1
bin/champsim_cah_flat_lru -w 200000 -i 3000000 "$TRACE" > "$OUT" 2>&1
echo "log: $OUT"
grep -E "^CPU 0 cumulative IPC|LLC LOAD|LLC AVERAGE MISS LATENCY|cpu0_L2C AVERAGE MISS LATENCY|cpu0_L1D AVERAGE MISS LATENCY" "$OUT"
LAT=$(grep -m1 "LLC AVERAGE MISS LATENCY" "$OUT" | awk '{print $(NF-1)}')
echo
echo "L_iso (LLC average miss latency, isolated misses): $LAT cycles"
echo "Expected about 200 (memory) + bus transfer + LLC fill; MLP-SBAR cost step = L_iso / 7.4 = $(awk -v l="$LAT" 'BEGIN{printf "%.0f", l/7.4}') cycles"
