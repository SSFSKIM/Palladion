#!/usr/bin/env bash
# GraphCost.StampGaps alone, unvalidated, under tools/measure (the on-demand job graph-cost-stamp-gaps, ci/jobs.d/n3.toml).
# Run from the checkout root inside tools/env:
#   cpp/graph/check/run_stamp_gaps.sh <graph-check binary> <out>
# Inside the measurement lock, right before the binary starts, the machine must be quiet, else nothing is measured
# (exit 75): a one-minute load below 4 (waited for up to PLD_STAMPGAPS_LOAD_WAIT s, default 600, since the job's own
# build just raised it), no other project's CI job (Runner.Worker) and no CI VM (tart run). The patterns are written so
# they never match this script's own command line. Then the GPU-quiet guard (gpu_quiet.sh: R1 a foreign palladiond,
# R2 another Palladion binary, R3 the GPU busy; L1 its clients, logged) reads the host right before the binary starts,
# refusing with 75, and right after it exits, still under the lock: R1 or R2 found then voids the measurement (exit 1,
# never 75, so the gate's busy-retry covers only runs that measured nothing) and ends stamp-gaps.log with its refused
# line (renamed stamp-gaps.refused.log where it cannot). It fails unless the case ran and passed (a skip fails), and
# when the device said its figures are not a measurement.
set -euo pipefail
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/gpu_quiet.sh"
[ "$#" = 2 ] || { echo "usage: run_stamp_gaps.sh <graph-check binary> <out>" >&2; exit 2; }
bin="$1" out="$2"
filter='GraphCost.StampGaps'
if [ "${PLD_STAMPGAPS_LOCKED-}" != 1 ]; then
  [ -x "$bin" ] || { echo "run_stamp_gaps.sh: no graph-check binary (build it first)" >&2; exit 2; }
  mkdir -p "$out"
  measure=tools/measure
  # The script test's stand-in for tools/measure, honoured only inside the run's TMPDIR (as run_graph_check.sh's are).
  [ -n "${PLD_MEASURE-}" ] && [ -n "${TMPDIR-}" ] && [[ "$PLD_MEASURE" == "${TMPDIR%/}/"* ]] && measure="$PLD_MEASURE"
  exec env PLD_STAMPGAPS_LOCKED=1 "$measure" bash "${BASH_SOURCE[0]}" "$bin" "$out"
fi
load1() { sysctl -n vm.loadavg 2>/dev/null | awk '{print $2}'; }
quiet_load() { awk -v l="$1" 'BEGIN { exit !(l != "" && l + 0 < 4) }'; }
wait_s="${PLD_STAMPGAPS_LOAD_WAIT:-600}" waited=0
l="$(load1)"
until quiet_load "$l"; do
  if [ "$waited" -ge "$wait_s" ]; then
    echo "run_stamp_gaps.sh: refused: one-minute load ${l:-unknown}, not below 4 after ${waited} s; nothing was measured" >&2
    exit 75
  fi
  sleep 10; waited=$((waited + 10)); l="$(load1)"
done
if pgrep -f 'Runner[.]Worker' >/dev/null; then
  echo "run_stamp_gaps.sh: refused: another project's CI job runs here (Runner.Worker); nothing was measured" >&2; exit 75
fi
if pgrep -f 'tart [r]un' >/dev/null; then
  echo "run_stamp_gaps.sh: refused: a CI VM runs here (tart run); nothing was measured" >&2; exit 75
fi
echo "run_stamp_gaps.sh: quiet: one-minute load $l (waited ${waited} s), no Runner.Worker, no tart run"
for v in $(compgen -e); do
  case "$v" in GTEST_*|MTL_*|VK_INSTANCE_LAYERS|VK_LOADER_LAYERS_*|PALLADION_GPU_API_VALIDATION_ONLY|PALLADION_GPU_HANG_TESTS) unset "$v" ;; esac
done
if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
if ! gpu_quiet_read before; then
  echo "run_stamp_gaps.sh: refused: gpu-quiet before: $gpu_quiet_rule: $gpu_quiet_found" >&2
  echo "run_stamp_gaps.sh: nothing was measured" >&2
  exit 75
fi
rc=0
env PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 PALLADION_GRAPH_COST=1 \
  PALLADION_GPU_ARTIFACTS="$out" "$bin" --gtest_filter="$filter" 2>&1 | tee "$out/stamp-gaps.log" || rc=$?
if ! gpu_quiet_read after; then
  echo "run_stamp_gaps.sh: refused: gpu-quiet after: $gpu_quiet_rule: $gpu_quiet_found" >&2
  # The log is the measurement: its last line says it is void, after a newline (a last line cut short never swallows
  # it). One that cannot be marked leaves its normal path: stamp-gaps.refused.log is evidence, never fitted.
  log="$out/stamp-gaps.log"
  if printf '\nrefused: gpu-quiet after: %s: %s\n' "$gpu_quiet_rule" "$gpu_quiet_found" 2>/dev/null >> "$log"; then :
  elif mv -f "$log" "$out/stamp-gaps.refused.log" 2>/dev/null; then
    echo "run_stamp_gaps.sh: stamp-gaps.log could not be marked refused; renamed stamp-gaps.refused.log" >&2
  elif rm -f "$log" 2>/dev/null && [ ! -e "$log" ]; then
    echo "run_stamp_gaps.sh: stamp-gaps.log could not be marked refused or renamed; removed" >&2
  else
    echo "run_stamp_gaps.sh: stamp-gaps.log could not be marked refused, renamed or removed: it is no measurement" >&2
  fi
  exit 1
fi
[ "$rc" = 0 ] || { echo "run_stamp_gaps.sh: the binary exited $rc" >&2; exit 1; }
grep -q "^\[       OK \] $filter " "$out/stamp-gaps.log" ||
  { echo "run_stamp_gaps.sh: $filter did not pass (a skip fails)" >&2; exit 1; }
if grep -q '^stampgaps: not a measurement' "$out/stamp-gaps.log"; then
  echo "run_stamp_gaps.sh: the device validated or ran no kernels: not a measurement" >&2; exit 1
fi
echo "run_stamp_gaps.sh: $(grep -c '^stampgaps chain=' "$out/stamp-gaps.log") stampgaps lines in stamp-gaps.log"
