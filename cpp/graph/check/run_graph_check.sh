#!/usr/bin/env bash
# Runs graph-check on this host's executors (ci/jobs.d/n3.toml). Run from the checkout root inside tools/env.
#   cpp/graph/check/run_graph_check.sh check <graph-check binary> <out>
# The mode is an argument, given by the job's own line; nothing inherited chooses or changes what it runs. Only
# `check` exists: the cost cases (GraphCost*) stay in the binary, and their job waits for a shared GPU lock (N2).
#
# check: GraphCheck.* through N2's cpp/gpu/testkit/run_battery.sh and nothing else (one process per executor, each
#   under its backend's validation, the battery's watchdog and pid lock, artifacts under <out>/<executor>/).
#    - Every inherited validation, hang-test, executor, driver and selection override is cleared first, every GTEST_*
#      variable among them (sharding, repeat, shuffle, disabled tests, fail-fast, output), and the filter is
#      GraphCheck.*.
#    - Which executors: by $PALLADION_GATE_HOST, the role the gate runs the job as. linux: lavapipe alone, which needs
#      the install's cpu-vulkan extra (`tools/bootstrap --require-extra cpu-vulkan` fails naming the extra and the
#      fix); linux is not a host of the job until the lock defines that extra. Any other role, or none: the host's GPU
#      executors as run_battery.sh picks them; the extra is never read.
#    - It fails by name unless every executor that ran completed every GraphCheck.* test and passed it: GoogleTest's
#      completion line ("N tests from ... ran.") and its pass line ("[  PASSED  ] N tests.") must both give the count
#      the same binary lists for the filter (--gtest_list_tests, which opens no device). No GraphCheck case skips on a
#      device (a missing device fails under PALLADION_REQUIRE_GPU, which run_battery.sh sets), so a skip is a failure.
#      It also fails when one of the role's executors did not run (mac: metal and kosmickrisp; l4: vulkan; linux:
#      lavapipe), and when none ran.
#    - What it prints and writes (<out>/graph-check.log) is the battery's output filtered: each executor's header
#      becomes its name and its validation mode, and no absolute path and no NAME=value assignment passes. The
#      unfiltered stream exists only in a private temporary file, read for the counts and deleted.
set -euo pipefail
usage() { echo "usage: run_graph_check.sh check <graph-check binary> <out>" >&2; exit 2; }
[ "$#" -eq 3 ] || usage
mode="$1" bin="$2" out="$3"
[ "$mode" = check ] || usage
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
      VK_LOADER_DRIVERS_SELECT VK_LOADER_DRIVERS_DISABLE MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE
for v in $(compgen -e); do
  case "$v" in GTEST_*) unset "$v" ;; esac
done
export GTEST_FILTER="GraphCheck.*"

expected="$("$bin" --gtest_list_tests 2>/dev/null | grep -c '^  ' || true)"
[ "$expected" -gt 0 ] 2>/dev/null || { echo "run_graph_check.sh: the binary lists no GraphCheck test" >&2; exit 1; }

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

private="$(mktemp -d)"
trap 'rm -rf "$private"' EXIT
raw="$private/raw"
# The filter: a header "== <executor> <assignments>" becomes the executor and its validation mode; in every other line
# an absolute path becomes <path> and an assignment NAME=value becomes <assignment>.
filter() {
  awk '
    /^== / {
      v = "the testkit'"'"'s validation"
      if ($0 ~ /MTL_SHADER_VALIDATION=1/) v = "Metal debug layer and shader validation"
      else if ($0 ~ /MTL_DEBUG_LAYER=1/) v = "Metal debug layer"
      else if ($2 != "metal") v = "Khronos validation"
      print "== " $2 " (" v ")"; fflush(); next
    }
    {
      gsub(/(^|[^A-Za-z0-9_.~-])\/[^ \t"'"'"'),;]+/, " <path>")
      gsub(/[A-Z][A-Z0-9_]+=[^ \t]*/, "<assignment>")
      print; fflush()
    }'
}
rc=0
"$runner" "$bin" "$out" 2>&1 | tee "$raw" | filter | tee "$out/graph-check.log" || rc=$?

ran=$(awk '/^== /{print $2}' "$raw" | sort -u | tr '\n' ' ')
for e in $required; do
  [[ " $ran " == *" $e "* ]] || { echo "run_graph_check.sh: the $role host's executor $e did not run" >&2; rc=1; }
done
[ -n "${ran// /}" ] || { echo "run_graph_check.sh: no executor ran" >&2; rc=1; }
for e in $ran; do
  read -r done_n passed_n < <(awk -v e="$e" '
      /^== /{s=($2==e)}
      s&&/^\[==========\] [0-9]+ tests? from .* ran\./{d=$2}
      s&&/^\[  PASSED  \] [0-9]+ tests?\./{p=$4}
      END{print (d==""?"none":d), (p==""?"none":p)}' "$raw")
  if [ "$done_n" != "$expected" ] || [ "$passed_n" != "$expected" ]; then
    echo "run_graph_check.sh: executor $e completed $done_n and passed $passed_n of the $expected GraphCheck tests" >&2
    rc=1
  fi
done
exit "$rc"
