#!/usr/bin/env bash
# Runs graph-check on this host's executors (ci/jobs.d/n3.toml). Run from the checkout root inside tools/env.
#   cpp/graph/check/run_graph_check.sh check|cost <graph-check binary> <out>
# The mode is an argument, given by the job's own line; nothing inherited chooses or changes what it runs.
#
# check: GraphCheck.* through N2's cpp/gpu/testkit/run_battery.sh and nothing else (one process per executor, each
#   under its backend's validation, the battery's watchdog and pid lock, artifacts under <out>/<executor>/).
#    - Every inherited validation, hang-test, executor, driver and selection override is cleared first, in one block,
#      before anything the run sets: every GTEST_* variable (sharding, repeat, shuffle, disabled tests, fail-fast,
#      output), and every VK_* variable but the layer search paths (below). The filter is GraphCheck.*.
#    - Which executors: by $PALLADION_GATE_HOST, the role the gate runs the job as. linux: lavapipe alone, which needs
#      the install's cpu-vulkan extra (`tools/bootstrap --require-extra cpu-vulkan` fails naming the extra and the
#      fix) and its manifest, PALLADION_LAVAPIPE_ICD (with PALLADION_LAVAPIPE_LIBRARY_PATH when set), as the install's
#      environment (tools/env) supplies them: the script names no driver path of its own, and fails by name where the
#      manifest is absent. linux is not a host of the job until the lock defines that extra. Any other role, or none:
#      the host's GPU executors as run_battery.sh picks them; the extra is never read and lavapipe is not run.
#    - It fails by name unless every executor that ran completed every GraphCheck.* test and passed it: GoogleTest's
#      completion line ("N tests from ... ran.") and its pass line ("[  PASSED  ] N tests.") must both give the count
#      the same binary lists for the filter (--gtest_list_tests, which opens no device). No GraphCheck case skips on a
#      device (a missing device fails under PALLADION_REQUIRE_GPU, which run_battery.sh sets), so a skip is a failure.
#      It also fails when one of the role's executors did not run (mac: metal and kosmickrisp; l4: vulkan; linux:
#      lavapipe), and when none ran. A failing executor's line names its artifact directory (<out>/<executor>/, which
#      run_battery.sh's testkit writes unfiltered and which stays on the host).
#    - What it prints and writes (<out>/graph-check.log) is the battery's output filtered: each executor's header
#      becomes its name and its validation mode, and no absolute path and no NAME=value assignment passes. The
#      unfiltered stream exists only in a private temporary file, read for the counts and deleted.
#
# cost: Sizes/GraphCost.* and GraphCostWarm.* on the host's GPU executor alone (metal on macOS, vulkan on Linux; never
#   on the linux role's CPU driver), WITHOUT validation, one process run directly (not through the battery).
#    - The GPU lock is one primitive, flock(2) on a per-user lock file, taken without waiting on an inherited
#      descriptor (`flock -n` on Linux, `lockf -t 0` on macOS) and so held by the GPU process itself for its whole
#      life, by anything it leaves running too; a held lock refuses the run by name. The battery's pid file names the
#      GPU process (it is written by the process that then execs the binary), so a battery started behind it refuses;
#      a live pid already in it refuses this run, and a pid that cannot be written keeps the binary from starting.
#      The battery itself checks then writes its pid file and takes no flock: until N2 has one shared primitive in
#      both runners, a cost run beside a battery is kept apart by C12's writer's word per run, not by this lock.
#    - It fails by name unless every family the binary lists for the filter (Sizes/GraphCost, GraphCostWarm)
#      completed with each of its listed tests OK: a skip (no timestamps on the device, the cost switch unread) fails.
#    - The same clearing block as check's runs first; after it, cost mode alone sets VK_LOADER_LAYERS_DISABLE=~implicit~
#      (every implicit Vulkan layer off), whatever value was inherited.
#    - Its output and <out>/graph-cost.log are filtered as check's are, the launching shell's report of a signal
#      death included.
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

# Nothing inherited overrides validation, the executors, the drivers, the hang cases or the selection. The one
# clearing block: everything the run sets comes after it. The linux role's lavapipe manifest is the install's, kept
# aside here and given back only to that role.
lavapipe_icd="${PALLADION_LAVAPIPE_ICD-}" lavapipe_lib="${PALLADION_LAVAPIPE_LIBRARY_PATH-}"
unset PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_HANG_TESTS PALLADION_GPU_COST \
      PALLADION_GRAPH_COST PALLADION_BATTERY_EXECUTORS PALLADION_GPU_EXECUTOR PALLADION_LAVAPIPE_ICD \
      PALLADION_LAVAPIPE_LIBRARY_PATH MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE
# Vulkan: a keep-list, not a deny-list. The Khronos layer's settings resolve environment first, then a settings file,
# then the application's VkLayerSettingsCreateInfoEXT (Vulkan-Utility-Libraries docs/layer_configuration.md, its
# priority order), so any inherited setting outranks what N2's testkit passes in code. A setting's environment name
# takes three forms, VK_KHRONOS_VALIDATION_<x>, then VK_VALIDATION_<x>, then a bare VK_<x>, and some the deprecated
# VK_LAYER_<x> (same document, "environment variable names"): the bare form cannot be told from a loader variable by
# its name, so every VK_* goes, VK_LAYER_SETTINGS_PATH (the settings file's path) and the loader's driver and layer
# switches with it, but the two layer search paths: VK_ADD_LAYER_PATH, by which the install's environment
# (tools/env) finds the layer, and VK_LAYER_PATH. The battery sets the driver per executor itself.
# Two things stay out of this script's reach. A settings file the layer finds by default (vk_layer_settings.txt in
# the working directory, or the user's settings.d) is not an environment variable. And a kept VK_LAYER_PATH can
# point discovery at another layer or none; the loud failure there is graph-check's own assertion on the device's
# validation state, which fails a device opened without the layer.
for v in $(compgen -e); do
  case "$v" in
    VK_LAYER_PATH|VK_ADD_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$v" ;;
  esac
done
private="$(mktemp -d)"
trap 'rm -rf "$private"' EXIT
raw="$private/raw"
# The filter: a header "== <executor> <assignments>" becomes the executor and its validation mode; in every other line
# an absolute path becomes <path> and an assignment NAME=value becomes <assignment>.
filter() {
  awk '
    /^== / {
      v = "the testkit'"'"'s validation"
      if ($3 == "no-validation") v = "no validation"
      else if ($0 ~ /MTL_SHADER_VALIDATION=1/) v = "Metal debug layer and shader validation"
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
if [ "$mode" = check ]; then
  export GTEST_FILTER="GraphCheck.*"

  # The count is the listing's only if the listing exited cleanly: a binary that prints names and then fails gives none.
  listing="$("$bin" --gtest_list_tests 2>/dev/null)" ||
    { echo "run_graph_check.sh: the binary's test listing failed" >&2; exit 1; }
  expected="$(grep -c '^  ' <<<"$listing" || true)"
  [ "$expected" -gt 0 ] 2>/dev/null || { echo "run_graph_check.sh: the binary lists no GraphCheck test" >&2; exit 1; }

  required=""
  case "$role" in
    linux)
      "$bootstrap" --require-extra cpu-vulkan
      [ -n "$lavapipe_icd" ] || {
        echo "run_graph_check.sh: PALLADION_LAVAPIPE_ICD is not set: the install's environment (tools/env) gives no" \
             "lavapipe manifest" >&2; exit 1; }
      [ -f "$lavapipe_icd" ] || { echo "run_graph_check.sh: PALLADION_LAVAPIPE_ICD names no file" >&2; exit 1; }
      export PALLADION_BATTERY_EXECUTORS=lavapipe PALLADION_LAVAPIPE_ICD="$lavapipe_icd"
      [ -z "$lavapipe_lib" ] || export PALLADION_LAVAPIPE_LIBRARY_PATH="$lavapipe_lib"
      required="lavapipe" ;;
    mac) required="metal kosmickrisp" ;;
    l4) required="vulkan" ;;
  esac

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
      echo "run_graph_check.sh: executor $e completed $done_n and passed $passed_n of the $expected GraphCheck tests;" \
           "its artifacts are in the artifacts directory's $e/ on this host (unfiltered, not printed here)" >&2
      rc=1
    fi
  done
  exit "$rc"
fi

# cost
# Vulkan's layer switches would put validation into a run whose cases assert an unvalidated device. The clearing block
# above already removed every inherited one (VK_INSTANCE_LAYERS, VK_LOADER_LAYERS_ENABLE and VK_LOADER_LAYERS_ALLOW
# among them: a layer the allow-list names cannot be disabled by the switch below), so cost mode unsets nothing of its
# own; what it sets comes after that block.
# An implicit layer (one a manifest in the loader's implicit search paths enables without the application naming it)
# could still load validation, and the backend cannot see one (device_vk.cpp reads only the environment's explicit
# switches), so the binary's own assertion of an unvalidated device (PLD_COST_OPEN, testkit::unvalidated) cannot catch
# it. This switch is what guarantees it: the Vulkan loader's VK_LOADER_LAYERS_DISABLE with the special value
# ~implicit~ disables every implicit layer on the system (Vulkan-Loader docs/LoaderInterfaceArchitecture.md, "Table of
# Debug Environment Variables", and docs/LoaderLayerInterface.md; loaders built with headers 1.3.262 or later, which the
# locked Vulkan SDK's, 1.4.363, is), unless VK_LOADER_LAYERS_ALLOW names the layer, which the clearing removed. Cost
# mode only: check mode deliberately leaves implicit layers as the battery has them.
export VK_LOADER_LAYERS_DISABLE='~implicit~'
[ "$role" = linux ] && { echo "run_graph_check.sh: no cost run on the linux role's CPU driver" >&2; exit 2; }
if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
filter_expr='Sizes/GraphCost.*:GraphCostWarm.*'
# The families and their tests, as the binary lists them (no device opened): "<family> <count>" per line.
"$bin" --gtest_list_tests --gtest_filter="$filter_expr" 2>/dev/null |
  awk '/^[^ ]/{f=$1; sub(/\.$/, "", f); order[++k]=f; next} /^  /{n[f]++} END{for(i=1;i<=k;i++) print order[i], n[order[i]]+0}' \
  > "$private/families"
for want in Sizes/GraphCost GraphCostWarm; do
  grep -q "^$want [1-9]" "$private/families" || { echo "run_graph_check.sh: the binary lists no $want test" >&2; exit 1; }
done

# The lock: flock(2) on a descriptor this shell holds, which the GPU process inherits (the filter's processes close it);
# taken without waiting.
gpulock="${TMPDIR:-/tmp}/palladion-graph-cost-$(id -u).lock"
pidfile="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid"
exec 9>>"$gpulock"
lrc=0
if [ "$(uname -s)" = Darwin ]; then lockf -s -t 0 9 || lrc=$?; else flock -n -E 75 9 || lrc=$?; fi
case "$lrc" in
  0) ;;
  75) echo "run_graph_check.sh: another cost run holds the GPU cost lock; refusing to start behind it" >&2; exit 3 ;;
  *) echo "run_graph_check.sh: the GPU cost lock could not be taken (the lock utility exited $lrc)" >&2; exit 3 ;;
esac
old="$(cat "$pidfile" 2>/dev/null || true)"
if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then
  echo "run_graph_check.sh: a battery process (pid $old) holds the GPU; refusing to start behind it" >&2
  exit 3
fi
mkdir -p "$out/$executor"
rc=0
# No assignment is written literally in the launching lines: a shell that reports a process killed by a signal quotes
# the command's unexpanded text, and that report must carry no value either.
costenv=(PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1
         PALLADION_GRAPH_COST=1 PALLADION_GPU_ARTIFACTS="$out")
# The process that writes the pid file execs the binary, so the file names the GPU process itself; both writes must
# succeed before the exec (a failure is reported without its path, and the binary does not start).
launch='{ echo "$$" > "$1" && echo "$$" > "$2"; } 2>/dev/null ||
  { echo "run_graph_check.sh: the GPU process could not publish its pid; not started" >&2; exit 4; }
shift 2; exec "$@"'
# The subshell's stderr joins the pipe, so the binary's stderr and the subshell's own report of a signal death both
# pass the filter; `|| exit` keeps the subshell from becoming the binary, so it is the one to report.
(
  echo "== $executor no-validation"
  env "${costenv[@]}" sh -c "$launch" sh "$pidfile" "$private/pid" "$bin" --gtest_filter="$filter_expr" || exit "$?"
) 2>&1 | tee "$raw" 9>&- | filter 9>&- | tee "$out/graph-cost.log" 9>&- || rc=$?
mine="$(cat "$private/pid" 2>/dev/null || true)"
if [ -n "$mine" ] && [ "$(cat "$pidfile" 2>/dev/null || true)" = "$mine" ]; then rm -f "$pidfile"; fi
while read -r family count; do
  ok="$(grep -c "^\[       OK \] $family\." "$raw" || true)"
  if [ "$ok" != "$count" ]; then
    echo "run_graph_check.sh: the cost family $family completed $ok of its $count tests" >&2
    rc=1
  fi
done < "$private/families"
exit "$rc"
