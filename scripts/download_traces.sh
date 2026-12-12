#!/usr/bin/env bash
# Download the 12 DPC-3 SPEC CPU2006 traces (~7.2 GB) into traces/ (or $TRACE_DIR) and verify their checksums.
# Same traces and checksums as ece752-mlp-baseline. Traces already present and correct are skipped.
# TRACE_SET=spec2017 scripts/download_traces.sh downloads the 8 DPC-3 SPEC CPU2017 traces instead (see trace_set.sh).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/scripts/trace_set.sh"
DIR="${TRACE_DIR:-$ROOT/traces}"
URL=https://dpc3.compas.cs.stonybrook.edu/champsim-traces/speccpu
sha() { if command -v sha256sum >/dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }
mkdir -p "$DIR" && cd "$DIR"
while read -r sum name; do
  if [ -s "$name" ] && [ "$(sha "$name" | awk '{print $1}')" = "$sum" ]; then echo "ok          $name"; continue; fi
  echo "downloading $name"
  curl -fL --retry 3 -o "$name" "$URL/$name"
  [ "$(sha "$name" | awk '{print $1}')" = "$sum" ] && echo "ok          $name" || { echo "CHECKSUM MISMATCH $name"; exit 1; }
done < "$SUMS"
