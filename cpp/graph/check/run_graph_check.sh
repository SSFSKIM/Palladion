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
# cost cases) out.
#
# PALLADION_GRAPH_COST=1 (the job graph-cost) runs GraphCost* instead, WITHOUT validation, on the host's GPU executor
# alone (metal on macOS, vulkan elsewhere; KosmicKrisp reports no timestamps). Not through run_battery.sh, whose Metal
# run always sets Metal's validation variables: the binary runs here, one process, behind the same pid lock
# run_battery.sh keeps (it refuses to start while a battery process of the user's is alive, and holds the lock while
# it runs).
set -euo pipefail
bin="${1:?usage: run_graph_check.sh <graph-check binary> <out> [gtest arguments...]}"
out="${2:?usage: run_graph_check.sh <graph-check binary> <out> [gtest arguments...]}"
shift 2
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
runner="${PLD_RUN_BATTERY:-$here/../../gpu/testkit/run_battery.sh}"  # a test's stand-in, else N2's script
bootstrap="${PLD_BOOTSTRAP:-tools/bootstrap}"

if [ "${PALLADION_GRAPH_COST:-}" = 1 ]; then
  [ "${PALLADION_GATE_HOST:-}" = linux ] && { echo "run_graph_check.sh: no cost run on a CPU driver" >&2; exit 2; }
  [ -x "$bin" ] || { echo "run_graph_check.sh: no binary at $bin (build it first)" >&2; exit 2; }
  if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
  lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid"
  if [ -f "$lock" ]; then
    old="$(cat "$lock" 2>/dev/null || true)"
    if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then
      echo "run_graph_check.sh: an earlier battery process (pid $old) has not gone; refusing to start behind it" >&2
      exit 3
    fi
  fi
  mkdir -p "$out/$executor"
  echo "== $executor (cost, no validation)"
  env PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 PALLADION_GRAPH_COST=1 \
    PALLADION_GPU_ARTIFACTS="$out" "${PLD_COST_RUNNER:-$bin}" --gtest_filter='GraphCost*' "$@" &
  pid=$!
  echo "$pid" > "$lock"
  rc=0
  wait "$pid" || rc=$?
  rm -f "$lock"
  exit "$rc"
fi
export GTEST_FILTER="${GTEST_FILTER:-GraphCheck.*}"

if [ "${PALLADION_GATE_HOST:-}" = linux ]; then
  "$bootstrap" --require-extra cpu-vulkan
  export PALLADION_BATTERY_EXECUTORS=lavapipe
  export PALLADION_LAVAPIPE_ICD="${PALLADION_LAVAPIPE_ICD:-/usr/share/vulkan/icd.d/lvp_icd.x86_64.json}"
fi
exec "$runner" "$bin" "$out" "$@"
