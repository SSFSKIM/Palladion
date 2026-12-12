#!/usr/bin/env bash
# Runs graph-check on this host's executors (ci/jobs.d/n3.toml). Run from the checkout root inside tools/env.
#   cpp/graph/check/run_graph_check.sh check <graph-check binary> <out>
#   cpp/graph/check/run_graph_check.sh cost  <graph-check binary> <out>
# The mode is an argument, given by the job's own line; no environment variable chooses it, and nothing inherited
# changes what a mode runs.
#
# check: GraphCheck.* through N2's cpp/gpu/testkit/run_battery.sh (one process per executor, each under its backend's
#   validation, its watchdog, its pid lock, artifacts under <out>/<executor>/). Every inherited validation, hang-test,
#   executor and driver override is cleared first, and the filter is GraphCheck.* whatever was inherited. Which
#   executors: by $PALLADION_GATE_HOST, the role the gate runs the job as.
#    - linux: lavapipe alone, which needs the install's cpu-vulkan extra: `tools/bootstrap --require-extra cpu-vulkan`
#      fails naming the extra and the fix where the machine lacks it. linux is not a host of the job until the lock
#      defines that extra (N2's M4); the decision is here for then.
#    - any other role, or none: the host's GPU executors as run_battery.sh picks them; the extra is never read.
#   It fails by name when an executor that opened a device ran zero tests, and when the role's executors did not all
#   run (mac: metal and kosmickrisp; l4: vulkan; linux: lavapipe).
# cost: the cost cases (Sizes/GraphCost.*, GraphCostWarm.*) WITHOUT validation, on the host's GPU executor alone (metal
#   on macOS, vulkan elsewhere; KosmicKrisp reports no timestamps), as one process run here: run_battery.sh's Metal run
#   always sets Metal's validation. It takes the battery's per-user pid lock atomically first (an exclusive create
#   naming this script's pid; a lock whose pid is dead is taken over; released only by its owner), so a battery and a
#   cost run exclude each other. It fails when either family ran zero tests.
# Logs name executors and reasons, never a path or an environment value.
set -euo pipefail
usage() { echo "usage: run_graph_check.sh check|cost <graph-check binary> <out>" >&2; exit 2; }
[ "$#" -eq 3 ] || usage
mode="$1" bin="$2" out="$3"
case "$mode" in check|cost) ;; *) usage ;; esac
[ -x "$bin" ] || { echo "run_graph_check.sh: no graph-check binary (build it first)" >&2; exit 2; }
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
runner="${PLD_RUN_BATTERY:-$here/../../gpu/testkit/run_battery.sh}"  # the script's test's stand-in, else N2's
bootstrap="${PLD_BOOTSTRAP:-tools/bootstrap}"
role="${PALLADION_GATE_HOST:-}"
mkdir -p "$out"

# Nothing inherited overrides validation, the executors, the drivers, the hang cases or the selection.
unset PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_HANG_TESTS PALLADION_GPU_COST \
      PALLADION_GRAPH_COST PALLADION_BATTERY_EXECUTORS PALLADION_GPU_EXECUTOR PALLADION_LAVAPIPE_ICD \
      PALLADION_LAVAPIPE_LIBRARY_PATH VK_DRIVER_FILES VK_ICD_FILENAMES VK_ADD_DRIVER_FILES VK_LOADER_LAYERS_DISABLE \
      VK_LOADER_DRIVERS_SELECT VK_LOADER_DRIVERS_DISABLE MTL_DEBUG_LAYER MTL_SHADER_VALIDATION \
      MTL_DEBUG_LAYER_ERROR_MODE GTEST_FILTER

# tests_in <log> <executor>: the count gtest announced in that executor's section ("Running N tests"), or empty.
tests_in() {
  awk -v e="$2" '/^== /{s=($2==e)} s&&/^\[==========\] Running [0-9]+ test/{print $3; exit}' "$1"
}

if [ "$mode" = check ]; then
  export GTEST_FILTER="GraphCheck.*"
  required=""
  case "$role" in
    linux)
      "$bootstrap" --require-extra cpu-vulkan
      export PALLADION_BATTERY_EXECUTORS=lavapipe
      export PALLADION_LAVAPIPE_ICD=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json
      required="lavapipe" ;;
    mac) required="metal kosmickrisp" ;;
    l4) required="vulkan" ;;
  esac
  log="$out/graph-check.log"
  rc=0
  "$runner" "$bin" "$out" 2>&1 | tee "$log" || rc=$?
  ran=$(awk '/^== /{print $2}' "$log" | sort -u | tr '\n' ' ')
  for e in $required; do
    [[ " $ran " == *" $e "* ]] || { echo "run_graph_check.sh: the $role host's executor $e did not run" >&2; rc=1; }
  done
  for e in $ran; do
    n="$(tests_in "$log" "$e")"
    [ -n "$n" ] && [ "$n" -gt 0 ] || { echo "run_graph_check.sh: executor $e ran no test" >&2; rc=1; }
  done
  [ -n "$ran" ] || { echo "run_graph_check.sh: no executor ran" >&2; rc=1; }
  exit "$rc"
fi

# cost
[ "$role" = linux ] && { echo "run_graph_check.sh: no cost run on a CPU driver" >&2; exit 2; }
if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid"
# take: an exclusive create of the lock holding our pid; a lock whose pid is dead is moved aside atomically and, if
# what was moved turns out to be live (another taker's), put back without overwriting.
take() {
  ( set -C; echo "$$" > "$lock" ) 2>/dev/null && return 0
  local old; old="$(cat "$lock" 2>/dev/null || true)"
  if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then
    echo "run_graph_check.sh: a battery process (pid $old) holds the GPU; refusing to start behind it" >&2
    return 1
  fi
  local aside="$lock.stale.$$"
  if mv "$lock" "$aside" 2>/dev/null; then
    local moved; moved="$(cat "$aside" 2>/dev/null || true)"
    if [ -n "$moved" ] && kill -0 "$moved" 2>/dev/null; then
      ln "$aside" "$lock" 2>/dev/null || true
      rm -f "$aside"
      echo "run_graph_check.sh: a battery process (pid $moved) holds the GPU; refusing to start behind it" >&2
      return 1
    fi
    rm -f "$aside"
  fi
  ( set -C; echo "$$" > "$lock" ) 2>/dev/null && return 0
  echo "run_graph_check.sh: another process took the GPU lock first; refusing to start" >&2
  return 1
}
release() { [ "$(cat "$lock" 2>/dev/null || true)" = "$$" ] && rm -f "$lock"; return 0; }
take || exit 3
trap release EXIT
mkdir -p "$out/$executor"
log="$out/graph-cost.log"
echo "== $executor (cost, no validation)"
rc=0
env PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 PALLADION_GRAPH_COST=1 \
  PALLADION_GPU_ARTIFACTS="$out" "${PLD_COST_RUNNER:-$bin}" --gtest_filter='Sizes/GraphCost.*:GraphCostWarm.*' 2>&1 |
  tee "$log" || rc=$?
for family in Sizes/GraphCost GraphCostWarm; do
  grep -q "^\[ RUN      \] $family\." "$log" || { echo "run_graph_check.sh: the cost family $family ran no test" >&2; rc=1; }
done
exit "$rc"
