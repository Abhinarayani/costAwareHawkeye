# Sourced by download_traces.sh, run_cah.sh and trace_lengths.sh: picks the trace list from TRACE_SET.
#   TRACE_SET=spec2006 (default)  12 DPC-3 SPEC CPU2006 traces, scripts/dpc3_traces.sha256
#   TRACE_SET=spec2017            8 DPC-3 SPEC CPU2017 traces, scripts/dpc3_traces_spec2017.sha256
# Sets SET (the suite name, used in result paths) and SUMS (the "<sha256> <trace file>" list). Needs ROOT.
SET=${TRACE_SET:-spec2006}
case "$SET" in
  spec2006) SUMS="$ROOT/scripts/dpc3_traces.sha256" ;;
  spec2017) SUMS="$ROOT/scripts/dpc3_traces_spec2017.sha256" ;;
  *) echo "TRACE_SET must be spec2006 or spec2017, not '$SET'" >&2; exit 1 ;;
esac
