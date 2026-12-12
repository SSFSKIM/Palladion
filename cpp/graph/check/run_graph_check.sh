#!/usr/bin/env bash
# Runs graph-check over the executors of this host (ci/jobs.d/n3.toml), through N2's cpp/gpu/testkit/run_battery.sh: one
# process per executor, each under its validation, with the battery's watchdog, its pid lock (shared with every
# battery on the host: one GPU) and its artifacts under <out>/<executor>/. Run from the checkout root inside tools/env.
#   cpp/graph/check/run_graph_check.sh <graph-check binary> <out> [gtest arguments...]
#
# Which executors, decided by what the gate says this run is for: $PALLADION_GATE_HOST, the host role the gate runs
# the job as (tools/lib/gate.py sets it for every job).
#  - `linux` (a host with no GPU): only the CPU driver, lavapipe, which the install's `cpu-vulkan` extra provides. The
#    run was asked for linux, so a machine without that extra fails here, by name: `tools/bootstrap --require-extra
#    cpu-vulkan` names the extra, what is missing and the fix. The driver's ICD manifest is
#    $PALLADION_LAVAPIPE_ICD, else Mesa's at /usr/share/vulkan/icd.d/lvp_icd.x86_64.json.
#  - any other role (mac, l4), or none (a run by hand): the host's GPU executors as run_battery.sh picks them, and the
#    extra is never read, so a host without it is never failed for it.
# GTEST_FILTER, when unset, is GraphCheck.*: it also keeps run_battery.sh's own extra runs (the battery's cache and
# cost cases) out. PALLADION_GRAPH_COST=1 runs GraphCost.* instead, without validation (the job graph-cost).
set -euo pipefail
bin="${1:?usage: run_graph_check.sh <graph-check binary> <out> [gtest arguments...]}"
out="${2:?usage: run_graph_check.sh <graph-check binary> <out> [gtest arguments...]}"
shift 2
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
runner="${PLD_RUN_BATTERY:-$here/../../gpu/testkit/run_battery.sh}"  # a test's stand-in, else N2's script
bootstrap="${PLD_BOOTSTRAP:-tools/bootstrap}"

if [ "${PALLADION_GRAPH_COST:-}" = 1 ]; then
  export GTEST_FILTER="GraphCost.*" PALLADION_GPU_NO_VALIDATION=1
else
  export GTEST_FILTER="${GTEST_FILTER:-GraphCheck.*}"
fi

if [ "${PALLADION_GATE_HOST:-}" = linux ]; then
  [ "${PALLADION_GRAPH_COST:-}" = 1 ] && { echo "run_graph_check.sh: no cost run on a CPU driver" >&2; exit 2; }
  "$bootstrap" --require-extra cpu-vulkan
  export PALLADION_BATTERY_EXECUTORS=lavapipe
  export PALLADION_LAVAPIPE_ICD="${PALLADION_LAVAPIPE_ICD:-/usr/share/vulkan/icd.d/lvp_icd.x86_64.json}"
fi
exec "$runner" "$bin" "$out" "$@"
