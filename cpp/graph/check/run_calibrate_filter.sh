#!/usr/bin/env bash
# GraphCost.CalibrateFilter alone, validated before measurement, under tools/measure (the on-demand job graph-cost-calibrate-filter,
# ci/jobs.d/n3.toml): the test filter's calibration sweep, two full passes over it within the one run (calibrate_filter.h).
# Run from the checkout root inside tools/env:
#   cpp/graph/check/run_calibrate_filter.sh <graph-check binary> <out>
# Inside the measurement lock, right before the binary starts, the machine must be quiet, else nothing is measured
# (exit 75): a one-minute load below 4 (waited for up to PLD_CALIBRATE_LOAD_WAIT s, default 600, since the job's own
# build just raised it), no other project's CI job (Runner.Worker) and no CI VM (tart run). The patterns are written so
# they never match this script's own command line. Then the GPU-quiet guard (gpu_quiet.sh: R1 a foreign palladiond,
# R2 another Palladion binary, R3 the GPU busy; L1 its clients, logged) reads the host before both launches,
# refusing with 75, and right after it exits, still under the lock: R1 or R2 found then voids the measurement (exit 1,
# never 75, so the gate's busy-retry covers only runs that measured nothing), and marks the artifact refused
# (its `refused` line, calibrate_io.h), removing it where the line does not append.
# It fails unless the case ran and passed (a skip fails), when the
# device said its figures are not a measurement, and when it left no complete artifact (<out>/calibrate-filter-points.txt,
# calibrate_io.h), from which build/<preset>/bin/graph-calibrate-refit <artifact> fits the points again on any CPU.
set -euo pipefail
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/gpu_quiet.sh"
[ "$#" = 2 ] || { echo "usage: run_calibrate_filter.sh <graph-check binary> <out>" >&2; exit 2; }
bin="$1" out="$2"
filter='GraphCost.CalibrateFilter'
if [ "${PLD_CALIBRATE_LOCKED-}" != 1 ]; then
  [ -x "$bin" ] || { echo "run_calibrate_filter.sh: no graph-check binary (build it first)" >&2; exit 2; }
  mkdir -p "$out"
  measure=tools/measure
  # The script test's stand-in for tools/measure, honoured only inside the run's TMPDIR (as run_graph_check.sh's are).
  [ -n "${PLD_MEASURE-}" ] && [ -n "${TMPDIR-}" ] && [[ "$PLD_MEASURE" == "${TMPDIR%/}/"* ]] && measure="$PLD_MEASURE"
  exec env PLD_CALIBRATE_LOCKED=1 "$measure" bash "${BASH_SOURCE[0]}" "$bin" "$out"
fi
load1() { sysctl -n vm.loadavg 2>/dev/null | awk '{print $2}'; }
quiet_load() { awk -v l="$1" 'BEGIN { exit !(l != "" && l + 0 < 4) }'; }
# A reused output directory: an earlier run's artifact never stands in for this one's.
rm -f "$out/calibrate-filter-points.txt"
for v in $(compgen -e); do
  case "$v" in GTEST_*|MTL_*|VK_INSTANCE_LAYERS|VK_LOADER_LAYERS_*|PALLADION_GPU_API_VALIDATION_ONLY|PALLADION_GPU_HANG_TESTS|PALLADION_GPU_NO_VALIDATION|PALLADION_GPU_ARTIFACTS|PLD_CALIBRATE_VALIDATE) unset "$v" ;; esac
done
if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
quiet_before_launch() {
  local l
  local wait_s="${PLD_CALIBRATE_LOAD_WAIT:-600}" waited=0
  l="$(load1)"
  until quiet_load "$l"; do
    if [ "$waited" -ge "$wait_s" ]; then
      echo "run_calibrate_filter.sh: refused: one-minute load ${l:-unknown}, not below 4 after ${waited} s; nothing was measured" >&2
      exit 75
    fi
    sleep 10; waited=$((waited + 10)); l="$(load1)"
  done
  if pgrep -f 'Runner[.]Worker' >/dev/null; then
    echo "run_calibrate_filter.sh: refused: another project's CI job runs here (Runner.Worker); nothing was measured" >&2; exit 75
  fi
  if pgrep -f 'tart [r]un' >/dev/null; then
    echo "run_calibrate_filter.sh: refused: a CI VM runs here (tart run); nothing was measured" >&2; exit 75
  fi
  echo "run_calibrate_filter.sh: quiet: one-minute load $l (waited ${waited} s), no Runner.Worker, no tart run"
  if ! gpu_quiet_read before; then
    echo "run_calibrate_filter.sh: refused: gpu-quiet before: $gpu_quiet_rule: $gpu_quiet_found" >&2
    echo "run_calibrate_filter.sh: nothing was measured" >&2
    exit 75
  fi
}
quiet_before_launch
# Exercise both queue shapes under the backend's validation before launching any measurement. Check
# the device's actual validation state, not just the switches; a skip is not a pass.
validation=()
if [ "$executor" = metal ]; then
  validation=(MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert)
fi
validated="$out/calibrate-filter-validated.log"
if ! env PLD_CALIBRATE_VALIDATE=1 ${validation[@]+"${validation[@]}"} PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GRAPH_COST=1 \
     "$bin" --gtest_filter="$filter" 2>&1 | gpu_quiet_path | tee "$validated" ||
   ! grep -q "^\[       OK \] $filter " "$validated" ||
   ! grep -q '^calibrate-filter device class=.* validation=on ' "$validated"; then
  echo "run_calibrate_filter.sh: validated pass failed or did not run; nothing was measured" >&2
  exit 1
fi
# Validation may take long enough for a competing client to arrive. Refresh both the veto and the
# baseline for the after-read immediately before measurement (including a diagnostic-only run).
quiet_before_launch
rc=0
env PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 PALLADION_GRAPH_COST=1 \
  PALLADION_GPU_ARTIFACTS="$out" "$bin" --gtest_filter="$filter" 2>&1 | gpu_quiet_path | tee "$out/calibrate-filter.log" || rc=$?
art="$out/calibrate-filter-points.txt"
if ! gpu_quiet_read after; then
  echo "run_calibrate_filter.sh: refused: gpu-quiet after: $gpu_quiet_rule: $gpu_quiet_found" >&2
  # The measurement is void: any artifact the run wrote is marked so (version 2's refused line), so no refit fits it.
  # An append that fails (a full disk) must leave no artifact that can be fitted: it is removed.
  if [ -f "$art" ] && ! grep -q '^refused ' "$art"; then
    # A leading newline: a last line left without its own (a short write of a `# note`) never swallows the record.
    if printf '\nrefused when=after rule=%s found=%s\n' "$gpu_quiet_rule" "$(gpu_quiet_pct "$gpu_quiet_found")" 2>/dev/null >> "$art"; then
      echo "run_calibrate_filter.sh: the artifact calibrate-filter-points.txt is marked refused" >&2
    elif rm -f "$art" 2>/dev/null && [ ! -e "$art" ]; then
      echo "run_calibrate_filter.sh: the artifact was removed: it could not be marked refused" >&2
    else
      echo "run_calibrate_filter.sh: the artifact calibrate-filter-points.txt could not be marked refused or removed: it is no measurement" >&2
    fi
  fi
  exit 1
fi
# The artifact (calibrate_io.h), every point as measured, ended before the fits: reported whatever the binary's exit, so
# a fit refused or wrong here is refitted on any CPU (graph-calibrate-refit) rather than measured again.
art_ok=0
if [ "${PLD_CALIBRATE_PREFLIGHT-}" = 1 ]; then
  grep -q '^calibrate-filter preflight verdict=' "$out/calibrate-filter.log" ||
    { echo "run_calibrate_filter.sh: missing preflight verdict" >&2; exit 1; }
elif [ -f "$art" ] && grep -q '^refused ' "$art"; then
  echo "run_calibrate_filter.sh: refused after preflight; nothing fitted" >&2
  exit 1
elif [ -f "$art" ] && grep -q '^end points=' "$art"; then
  art_ok=1
  echo "run_calibrate_filter.sh: artifact calibrate-filter-points.txt, $(grep -c '^point ' "$art" || true) points, complete;" \
    "refit on a CPU: build/release/bin/graph-calibrate-refit <artifacts>/calibrate-filter-points.txt"
else
  echo "run_calibrate_filter.sh: the artifact calibrate-filter-points.txt is $([ -f "$art" ] && echo incomplete || echo missing)" >&2
fi
refit="$(dirname "$bin")/graph-calibrate-refit"
if [ "$rc" != 0 ]; then
  # An overcharge failure records its verdict before the binary exits nonzero. A quiet after-read
  # can expose that refusal, but must never release a passing row from a failed job.
  if [ "$art_ok" = 1 ]; then "$refit" --guard-clear --refusal-only "$art" || :; fi
  echo "run_calibrate_filter.sh: the binary exited $rc" >&2
  exit 1
fi
grep -q "^\[       OK \] $filter " "$out/calibrate-filter.log" ||
  { echo "run_calibrate_filter.sh: $filter did not pass (a skip fails)" >&2; exit 1; }
if grep -q '^calibrate-filter: not a measurement' "$out/calibrate-filter.log"; then
  echo "run_calibrate_filter.sh: the device validated or ran no kernels: not a measurement" >&2; exit 1
fi
[ "${PLD_CALIBRATE_PREFLIGHT-}" != 1 ] || exit 0
[ "$art_ok" = 1 ] || { echo "run_calibrate_filter.sh: no complete artifact, so no refit could run" >&2; exit 1; }
# Until the quiet after-read and the job's own checks pass, even a pair of passing verdicts is pending.
"$refit" --guard-clear "$art"
echo "run_calibrate_filter.sh: $(grep -c '^calibrate-filter point ' "$out/calibrate-filter.log") calibrate-filter points in calibrate-filter.log"
