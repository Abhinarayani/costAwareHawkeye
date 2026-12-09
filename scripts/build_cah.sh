#!/usr/bin/env bash
# Build every shared-configuration binary in one go: bin/champsim_cah_<flat|ddr>_<policy>.
#   scripts/build_cah.sh [policy ...]        (default: lru hawkeye)
# All binaries come from cah_config.json via scripts/make_configs.py, so they simulate the same machine.
# Note: ./config.sh rewrites the tracked generated files (_configuration.mk, *.options); do not commit those changes.
set -euo pipefail
cd "$(dirname "$0")/.."

mapfile -t CONFIGS < <(python3 scripts/make_configs.py "$@")
# --join chain: one binary per file. The default ("product") would merge the files into a single machine.
./config.sh --join chain "${CONFIGS[@]}" >/dev/null
make -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" >/dev/null
for c in "${CONFIGS[@]}"; do
  ls -l "bin/$(basename "$c" .json | sed 's/^/champsim_cah_/')"
done
