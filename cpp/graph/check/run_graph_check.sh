#!/usr/bin/env bash
# Runs graph-check on this host's executors (ci/jobs.d/n3.toml). Run from the checkout root inside tools/env.
#   cpp/graph/check/run_graph_check.sh check|cost|judge <graph-check binary> <out> [<metal setting>...]
# The mode is an argument, given by the job's own line; nothing inherited chooses or changes what it runs. So are the
# Metal compiler settings of the offline libraries (macOS, below): each `none` (no -std) or a value for metal's -std
# (metal4.0, say); none given is `none`; cost mode takes one, check mode one or more, judge mode none.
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
#    - On macOS, before the battery: the offline libraries of graph-cost's salted class on SaltedCopyUnderValidation's
#      fixed salt (f0c0ffee), one set per setting, written and compiled as cost mode's offline arm does (all modules at
#      once), their directory handed to the battery's processes (PALLADION_GRAPH_CHECK_METALLIB_DIR) for that case's
#      validated load from data. A setting the compiler refuses (an empty kernel does not compile under it) is printed
#      by name and fails nothing; any other failure to build fails the run. Where the tools check finds no Metal
#      compiler, one line says what is missing and nothing is built.
#    - What it prints and writes (<out>/graph-check.log) is the battery's output filtered: each executor's header
#      becomes its name and its validation mode, and no absolute path and no NAME=value assignment passes. The
#      unfiltered stream exists only in a private temporary file, read for the counts and deleted.
#
# cost: the cost cases (Sizes/GraphCost.*, the warming arms GraphCostWarm.*, GraphCostWarmCache.*,
#   Threads/GraphCostWarmThreads.*, and the memory arms GraphCostMemory.*) on the host's GPU executor alone (metal on
#   macOS, vulkan on Linux; never on the linux role's CPU driver), WITHOUT validation, run directly (not through the
#   battery), as a sequence of launches, each a process of its own so no arm inherits another's compiled state.
#   A cold arm warms the salted copy of the class
#   (cpp/graph/check/salt.h) under a salt drawn here for it, at least 0xF0000000, so its code is new to every cache:
#   warming with the caches off; the class created on 1, 4 and 8 threads, a salt each; the layer's persistent cache in
#   a first process with an empty directory, a second, and a fresh third after both exited, on one salt; then the
#   shipped code unsalted, twice (the second finding it where the first left it); on Linux, NVIDIA's driver disk cache
#   on, salted into an empty directory and again from what that filled, then unsalted twice; on macOS, the
#   text-to-library step alone (GraphCostText.*, a salt of its own), the archive arm (graph-cost-coldcache, beside the
#   binary: Apple's cache in a folder of its own bundle identifier, removed by a checked delete before each of its
#   processes and after them, the layer's cache empty then full on one salt, then the text-to-library step alone in the
#   emptied folder), then the eviction probe in that folder alone (MTL_SHADER_CACHE_SIZE, one and a half times one
#   set's footprint, set for its five processes only: a control, salt C then C again, then salt A, B, A again); on
#   macOS the offline arm (below); then the kernels' cases; the memory arms (cpp/graph/check/memory_arms.h); the runs
#   (Sizes/GraphCostRuns.*); and last case (f)'s judge, GraphCost.TimestampsAgainstEstimates (dispatch_timing.h), whose
#   two median rules fail only unvalidated, so only here; the listing must name it exactly or nothing launches.
#    - The offline arm (macOS): the twelve salted modules' Metal text on a salt of its own, written by the binary
#      (GraphCostMsl.*), compiled by Apple's command-line tools as a build would, `xcrun -sdk macosx metal -c
#      -fmetal-math-mode=safe -fpreserve-invariance -fmetal-math-fp32-functions=fast [-std=<setting>]` then `metallib`,
#      each module apart, timed serially and with every module at once; then the libraries loaded from data in a
#      process of their own (GraphCostOffline.*), and that time set beside the text-to-library step's. The compiler's
#      version line is printed once. The tools check (xcrun finds metal and metallib, and metal runs) gates the arm:
#      where it fails, one line says what is missing and nothing of the arm runs or fails. A refused setting (an empty
#      kernel does not compile under it) is printed by name and fails nothing; any other failure to build fails the
#      run. PLD_XCRUN, the script test's stand-in for xcrun, is honoured only
#      inside the run's TMPDIR, as PLD_GETCONF is.
#   Every warming launch dispatches each pipeline it made and prints the digest of what they wrote, which must be one
#   across the launches (a salt changes no result), or the run fails by name.
#    - The GPU lock is one primitive, flock(2) on a per-user lock file, taken once without waiting on a descriptor every
#      launch inherits (`flock -n` on Linux, `lockf -t 0` on macOS) and so held by each GPU process for its whole life,
#      by anything it leaves running too; a held lock refuses the run by name. The battery's pid file names the GPU
#      process of the launch running (it is written by the process that then execs the binary) and this script between
#      launches, so a battery started behind it refuses; a live pid of another owner in it refuses the launch, and a pid
#      that cannot be written keeps the binary from starting. The battery itself checks then writes its pid file and
#      takes no flock: until N2 has one shared primitive in both runners, a cost run beside a battery is kept apart by
#      C12's writer's word per run, not by this lock.
#    - It fails by name unless the binary's listing succeeded and lists every family, and each launch completed with
#      every test its own filter lists OK: a skip (no timestamps on the device, the cost switch unread) fails.
#    - The same clearing block as check's runs first; after it, cost mode alone sets VK_LOADER_LAYERS_DISABLE=~implicit~
#      (every implicit Vulkan layer off), whatever value was inherited, and clears what it sets per launch: the cost
#      cases' own variables and NVIDIA's shader disk cache switches.
#    - The directories the launches use are the job's own, made empty under <out>: the layer's cache, and the driver's
#      cache directories (one for the launches with the driver's cache off, one for those with it on). After each launch
#      on Linux it prints whether the driver's directory holds anything, so whether the switch was honoured is the run's
#      own line, not an assumption.
#    - Its output and <out>/graph-cost.log are filtered as check's are, the launching shell's report of a signal
#      death included.
#
# judge: case (f)'s judge alone, GraphCost.TimestampsAgainstEstimates (dispatch_timing.h), the mini's timed row
#   (graph-cost-judge): cost mode's environment, lock, pid file, filter and log (<out>/graph-cost.log) with one launch and
#   nothing else (no warming, archive, offline, kernel, memory or runs arm). It requires the binary to list that test by
#   its exact name before anything launches, and takes no Metal setting. As run_stamp_gaps.sh does, it runs itself
#   under the machine's measurement lock (tools/measure; calls do not nest, so the job line does not wrap it) and, inside
#   it right before the binary starts, refuses (75, nothing measured) unless the one-minute load is below 4 (waited for
#   up to PLD_JUDGE_LOAD_WAIT s, default 600, since the job's own build just raised it), no other project's CI job
#   (Runner.Worker) and no CI VM (tart run) runs; the patterns never match this script's own command line. Its log says
#   whether the run held the lock (PALLADION_MEASURE_LOCK_FILE, which tools/measure exports; its path is not printed)
#   and the load average before and after the launch.
set -euo pipefail
usage() { echo "usage: run_graph_check.sh check|cost|judge <graph-check binary> <out> [<metal setting>...]" >&2; exit 2; }
[ "$#" -ge 3 ] || usage
mode="$1" bin="$2" out="$3"
case "$mode" in check|cost|judge) ;; *) usage ;; esac
[ "$mode" != judge ] || [ "$#" = 3 ] || usage
shift 3
# Judge mode runs itself under the measurement lock. The script test's stand-in for tools/measure is honoured only
# inside the run's TMPDIR (as PLD_XCRUN and PLD_GETCONF are).
if [ "$mode" = judge ] && [ "${PLD_JUDGE_LOCKED-}" != 1 ]; then
  [ -x "$bin" ] || { echo "run_graph_check.sh: no graph-check binary (build it first)" >&2; exit 2; }
  measure=tools/measure
  [ -n "${PLD_MEASURE-}" ] && [ -n "${TMPDIR-}" ] && [[ "$PLD_MEASURE" == "${TMPDIR%/}/"* ]] && measure="$PLD_MEASURE"
  exec env PLD_JUDGE_LOCKED=1 "$measure" bash "${BASH_SOURCE[0]}" "$mode" "$bin" "$out"
fi
metal_settings=("$@")
[ "${#metal_settings[@]}" -gt 0 ] || metal_settings=(none)
[ "$mode" = check ] || [ "${#metal_settings[@]}" = 1 ] || usage
seen_settings=" "
for v in "${metal_settings[@]}"; do
  # salt, settings and compiler name the offline-library directory's own files, beside a directory per setting.
  [[ "$v" =~ ^[a-z][a-z0-9.-]*$ && "$seen_settings" != *" $v "* && ! "$v" =~ ^(salt|settings|compiler)$ ]] || usage
  seen_settings+="$v "
done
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
      PALLADION_LAVAPIPE_LIBRARY_PATH MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE \
      PALLADION_GRAPH_CHECK_METALLIB_DIR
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
    GTEST_*|VK_*|MTL_SHADER_CACHE_SIZE) unset "$v" ;;
  esac
done
private="$(mktemp -d)"
apple_active=""
trap 'if [ -n "$apple_active" ]; then remove_apple_folder || true; fi; rm -rf "$private"' EXIT
raw="$private/raw"
# The filter: a header "== <executor> <assignments>" becomes the executor and its validation mode; in every other line
# an absolute path becomes <path> and an assignment NAME=value becomes <assignment>. A path relative to "<cache dir>"
# (the archive arm's names, which the binary and this script print with the cache directory already replaced) is left
# as it is: the marker is set aside while paths are replaced, so only its "/" is spared, never a path beside it.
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
      gsub(/<cache dir>\//, "<cache dir>\034")
      gsub(/(^|[^A-Za-z0-9_.~-])\/[^ \t"'"'"'),;]+/, " <path>")
      gsub(/<cache dir>\034/, "<cache dir>/")
      gsub(/[A-Z][A-Z0-9_]+=[^ \t]*/, "<assignment>")
      print; fflush()
    }'
}
# The offline route (macOS): the salted class's Metal text, written by the binary, compiled ahead of the run by Apple's
# command-line tools into one metallib per module (<stem>.metallib), as a build would make them.
offline_flags=(-fmetal-math-mode=safe -fpreserve-invariance -fmetal-math-fp32-functions=fast)
# Each tool and the writer run in a subshell whose stderr is captured, so the shell's own report of a signal death
# (which names this script's path) is captured with it, not printed.
# The tools check. Sets offline_refused (a stand-in for xcrun outside the run's TMPDIR: the run fails), else
# offline_missing (what the host lacks: the route does not run, and nothing fails), else offline_version (the
# compiler's version line, its first; no path).
offline_tools() {
  local t x tool
  offline_refused="" offline_missing="" offline_version="" xcrun=/usr/bin/xcrun
  if [ -n "${PLD_XCRUN-}" ]; then
    t="$(cd -P -- "${TMPDIR:-/nonexistent}" 2>/dev/null && pwd -P || true)"
    x="$(cd -P -- "$(dirname -- "$PLD_XCRUN")" 2>/dev/null && pwd -P || true)"
    if [[ -n "$t" && "$t" != / && -n "$x" && "$x/" == "$t"/* ]]; then xcrun="$x/$(basename -- "$PLD_XCRUN")"
    else offline_refused="a stand-in for xcrun outside the run's TMPDIR"; return 0; fi
  fi
  [ -x "$xcrun" ] || { offline_missing="xcrun"; return 0; }
  for tool in metal metallib; do
    ( "$xcrun" -sdk macosx --find "$tool" || exit "$?" ) >/dev/null 2>&1 ||
      offline_missing+="${offline_missing:+ and }$tool"
  done
  [ -z "$offline_missing" ] || return 0
  if ! offline_version="$( ( "$xcrun" -sdk macosx metal --version || exit "$?" ) 2>"$private/xcrun-err" | head -n 1)" ||
     [ -z "$offline_version" ]; then
    offline_missing="a metal that runs (its --version said: $(head -n 1 "$private/xcrun-err" | filter))"
    offline_version=""
  fi
  offline_version="$(filter <<<"$offline_version")"
}
# offline_write <salt> <dir>: the binary's writer (GraphCostMsl.*) writes the twelve salted modules' Metal text for the
# salt into the emptied directory, one <stem>.metal each. True when the process exited 0, its one test passed and the
# twelve files are there; otherwise its output is printed, filtered.
offline_write() {
  local wenv=(PALLADION_GRAPH_COST_MSL_DIR="$2" PALLADION_GRAPH_COST_SALT="$1") wrc=0
  rm -rf "$2"; mkdir -p "$2"
  ( env -u GTEST_FILTER "${wenv[@]}" "$bin" --gtest_filter='GraphCostMsl.*' || exit "$?" ) >"$private/writer-raw" 2>&1 \
    || wrc=$?
  if [ "$wrc" = 0 ] && grep -q '^\[       OK \] GraphCostMsl\.' "$private/writer-raw" &&
     [ "$(find "$2" -name '*.metal' | wc -l | tr -d ' ')" = 12 ]; then return 0; fi
  filter < "$private/writer-raw" >&2
  echo "run_graph_check.sh: the binary's writer did not write the twelve modules' Metal text" >&2
  return 1
}
# The wall clock in seconds, to the microsecond (bash 5's EPOCHREALTIME, else perl's).
now() {
  if [ -n "${EPOCHREALTIME-}" ]; then echo "${EPOCHREALTIME/,/.}"
  else perl -MTime::HiRes=time -e 'printf "%.6f\n", time'; fi
}
# One module: metal -c to <stem>.air, then metallib to <stem>.metallib, in <lib dir>; a failure leaves <stem>.failed
# naming the step. Each tool's stdout and stderr go to <stem>.err, never to the output unfiltered.
compile_one() {
  local src="$1" dst="$2" setting="$3" stem std=()
  stem="$(basename "$src" .metal)"
  [ "$setting" = none ] || std=("-std=$setting")
  if ! ( "$xcrun" -sdk macosx metal -c "${offline_flags[@]}" ${std[@]+"${std[@]}"} "$src" -o "$dst/$stem.air" ||
         exit "$?" ) >"$dst/$stem.err" 2>&1; then
    echo "metal -c" > "$dst/$stem.failed"; return 1
  fi
  ( "$xcrun" -sdk macosx metallib "$dst/$stem.air" -o "$dst/$stem.metallib" || exit "$?" ) >"$dst/$stem.err" 2>&1 ||
    { echo metallib > "$dst/$stem.failed"; return 1; }
}
# offline_compile <msl dir> <lib dir> <setting> serial|parallel: every module of the Metal text directory compiled into
# the emptied library directory, one after another (stopping at the first failure) or all at once. Sets offline_ms to
# the wall time, and offline_error to the first failing module's step and its tool's first error line (filtered), or
# to the count when fewer libraries than modules came out; empty when every module has its library.
offline_compile() {
  local src="$1" dst="$2" setting="$3" how="$4" f t0 t1 p pids=() n_src n_lib
  rm -rf "$dst"; mkdir -p "$dst"
  offline_error=""
  t0="$(now)"
  for f in "$src"/*.metal; do
    if [ "$how" = serial ]; then compile_one "$f" "$dst" "$setting" || break
    else compile_one "$f" "$dst" "$setting" & pids+=($!); fi
  done
  for p in ${pids[@]+"${pids[@]}"}; do wait "$p" || true; done
  t1="$(now)"
  offline_ms="$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.1f", (b - a) * 1000 }')"
  for f in "$dst"/*.failed; do
    [ -e "$f" ] || continue
    p="$(basename "$f" .failed)"
    offline_error="module $p: $(cat "$f") failed: $( { grep -m 1 'error' "$dst/$p.err" || head -n 1 "$dst/$p.err"; } |
                                                    filter | sed 's/^ *//' | tr -d '\n')"
    return 0
  done
  n_src="$(find "$src" -name '*.metal' | wc -l | tr -d ' ')"
  n_lib="$(find "$dst" -name '*.metallib' | wc -l | tr -d ' ')"
  [ "$n_lib" = "$n_src" ] || offline_error="$n_lib libraries from $n_src modules"
}
# std_probe <setting>: whether metal accepts the setting at all, by one empty kernel compiled under the arm's flags and
# -std=<setting> (`none` needs no probe). Sets probe_error to the compiler's first error line (filtered) when it does
# not. Only a setting refused here is a refusal, printed by name and failing nothing; once a setting is accepted, any
# failure to build its libraries fails the run.
std_probe() {
  probe_error=""
  [ "$1" != none ] || return 0
  rm -rf "$private/probe"; mkdir -p "$private/probe"
  echo 'kernel void pld_offline_probe() {}' > "$private/probe/probe.metal"
  if ! ( "$xcrun" -sdk macosx metal -c "${offline_flags[@]}" "-std=$1" "$private/probe/probe.metal" \
           -o "$private/probe/probe.air" || exit "$?" ) >"$private/probe/err" 2>&1; then
    probe_error="$( { grep -m 1 'error' "$private/probe/err" || head -n 1 "$private/probe/err"; } | filter |
                    sed 's/^ *//' | tr -d '\n')"
    return 1
  fi
}
# The settings, as the compile line says them.
std_words() { [ "$1" = none ] && echo "no -std" || echo "-std=$1"; }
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
  : > "$out/graph-check.log"
  # The offline libraries for SaltedCopyUnderValidation's validated load from data (macOS): one set per setting, on
  # that case's fixed salt, built before the battery and handed to its processes.
  if [ "$(uname -s)" = Darwin ]; then
    offline_tools
    if [ -n "$offline_refused" ]; then
      echo "run_graph_check.sh: $offline_refused; the offline libraries are not built" >&2; rc=1
    elif [ -n "$offline_missing" ]; then
      echo "graph-check offline libraries: not built, this host lacks $offline_missing; the validated load from data" \
           "does not run" | tee -a "$out/graph-check.log"
    else
      lib_root="$private/metallib"
      mkdir -p "$lib_root"
      if offline_write f0c0ffee "$private/msl"; then
        echo f0c0ffee > "$lib_root/salt"
        : > "$lib_root/settings"
        echo "graph-check offline libraries: $offline_version; the salted class on salt 0xf0c0ffee, metal -c" \
             "${offline_flags[*]} then metallib, each module apart" | tee -a "$out/graph-check.log"
        for v in "${metal_settings[@]}"; do
          if ! std_probe "$v"; then
            mkdir -p "$lib_root/$v"
            echo "$probe_error" > "$lib_root/$v/refused"
            echo "$v" >> "$lib_root/settings"
            echo "graph-check offline libraries, setting $v ($(std_words "$v")): refused by the compiler (an empty" \
                 "kernel under it): $probe_error" | tee -a "$out/graph-check.log"
            continue
          fi
          offline_compile "$private/msl" "$lib_root/$v" "$v" parallel
          if [ -n "$offline_error" ]; then
            echo "run_graph_check.sh: the offline libraries of setting $v ($(std_words "$v")) did not build:" \
                 "$offline_error" | tee -a "$out/graph-check.log" >&2
            rc=1
          else
            echo "$v" >> "$lib_root/settings"
            echo "graph-check offline libraries, setting $v ($(std_words "$v")): 12 metallibs" |
              tee -a "$out/graph-check.log"
          fi
        done
        export PALLADION_GRAPH_CHECK_METALLIB_DIR="$lib_root"
      else
        rc=1
      fi
    fi
  fi
  "$runner" "$bin" "$out" 2>&1 | tee "$raw" | filter | tee -a "$out/graph-check.log" || rc=$?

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
# What a launch is told, and NVIDIA's shader disk cache: the script sets them per launch, and nothing inherited does.
for v in $(compgen -e); do
  case "$v" in PALLADION_GRAPH_COST_*|__GL_SHADER_DISK_CACHE*|XDG_CACHE_HOME) unset "$v" ;; esac
done
[ "$role" = linux ] && { echo "run_graph_check.sh: no cost run on the linux role's CPU driver" >&2; exit 2; }
if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
# The families and their tests, as the binary lists them for a filter (no device opened): "<family> <count>" per line.
# The listing counts only if it exited cleanly.
families() {
  local listing
  listing="$("${launch_bin:-$bin}" --gtest_list_tests --gtest_filter="$1" 2>/dev/null)" || return 1
  awk '/^[^ ]/{f=$1; sub(/\.$/, "", f); order[++k]=f; next} /^  /{n[f]++}
       END{for(i=1;i<=k;i++) print order[i], n[order[i]]+0}' <<<"$listing"
}
if [ "$mode" = cost ]; then
  every='Sizes/GraphCost.*:GraphCostWarm.*:GraphCostWarmCache.*:Threads/GraphCostWarmThreads.*:GraphCostMemory.*'
  every+=':Sizes/GraphCostRuns.*'
  families "$every" > "$private/families" || { echo "run_graph_check.sh: the binary's test listing failed" >&2; exit 1; }
  for want in Sizes/GraphCost GraphCostWarm GraphCostWarmCache Threads/GraphCostWarmThreads GraphCostMemory \
      Sizes/GraphCostRuns; do
    grep -q "^$want [1-9]" "$private/families" || { echo "run_graph_check.sh: the binary lists no $want test" >&2; exit 1; }
  done
fi
# Case (f)'s judge, by its exact name: this job is where it runs unvalidated, the only place its two median rules fail.
judge='GraphCost.TimestampsAgainstEstimates'
{ families "$judge" > "$private/judge-family" && grep -qx 'GraphCost 1' "$private/judge-family"; } ||
  { echo "run_graph_check.sh: the binary lists no $judge test" >&2; exit 1; }
# On macOS the archive arm's binary, graph-cost-coldcache, built beside graph-check (cpp/graph/check/CMakeLists.txt).
coldbin="$(dirname "$bin")/graph-cost-coldcache"
if [ "$executor" = metal ] && [ "$mode" = cost ]; then
  [ -x "$coldbin" ] || { echo "run_graph_check.sh: no graph-cost-coldcache beside the graph-check binary (build it)" >&2; exit 2; }
  launch_bin="$coldbin" families 'GraphCostColdCache.*' > "$private/cold-families" && grep -q '^GraphCostColdCache 1$' "$private/cold-families" ||
    { echo "run_graph_check.sh: graph-cost-coldcache lists no GraphCostColdCache test" >&2; exit 1; }
fi

# The lock: flock(2) on a descriptor this shell holds, which every launch's GPU process inherits (the filter's processes
# close it); taken without waiting.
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
# The job's own cache directories, made empty here (each a path under this job's artifacts; their names alone are
# printed).
layer_cache="$out/graph-cost-layer-cache"
driver_off="$out/graph-cost-driver-cache-off" driver_on="$out/graph-cost-driver-cache-on"
rm -rf "$layer_cache" "$driver_off" "$driver_on"
mkdir -p "$layer_cache" "$driver_off" "$driver_on"
: > "$out/graph-cost.log"
: > "$raw"
echo "graph-cost $executor: every launch runs with the Vulkan loader's implicit layers disabled (VK_LOADER_LAYERS_DISABLE" \
     "set to $VK_LOADER_LAYERS_DISABLE: every implicit Vulkan layer off$([ "$executor" = metal ] &&
     echo "; Metal reads no Vulkan variable"))" | tee -a "$out/graph-cost.log"
rc=0
# No assignment is written literally in the launching lines: a shell that reports a process killed by a signal quotes
# the command's unexpanded text, and that report must carry no value either.
# The process that writes the pid file execs the binary, so the file names the GPU process itself; both writes must
# succeed before the exec (a failure is reported without its path, and the binary does not start).
launch_line='{ echo "$$" > "$1" && echo "$$" > "$2"; } 2>/dev/null ||
  { echo "run_graph_check.sh: the GPU process could not publish its pid; not started" >&2; exit 4; }
shift 2; exec "$@"'
# launch <name> <filter> <driver cache: off|on> [NAME=value...]: one process of the binary on the filter, under the lock
# and the pid rule; fails the run by name unless every test the filter lists completed OK in it. It leaves launch_ok
# set when this launch itself passed and empty when it failed, whatever rc held before, so a loop that stops on its
# own launch's failure reads launch_ok, not a change in rc (which an earlier failure would hide).
launch_failed() { rc=1; launch_ok=""; }
launch() {
  launch_ok=1
  local name="$1" filt="$2" driver="$3" dir mine fam count ok lrc=0 owner
  shift 3
  if ! families "$filt" > "$private/launch-families" || ! grep -q ' [1-9]' "$private/launch-families"; then
    echo "run_graph_check.sh: launch '$name': the binary lists no test for it" >&2; launch_failed; return
  fi
  owner="$(cat "$pidfile" 2>/dev/null || true)"
  if [ -n "$owner" ] && [ "$owner" != "$$" ] && kill -0 "$owner" 2>/dev/null; then
    echo "run_graph_check.sh: launch '$name': a battery process (pid $owner) holds the GPU; not started" >&2
    launch_failed; return
  fi
  if [ "$driver" = on ]; then dir="$driver_on"; else dir="$driver_off"; fi
  # NVIDIA's shader disk cache, by the switches its driver README documents (Chapter 11, "Specifying OpenGL
  # Environment Variable Settings", 615 series: https://download.nvidia.com/XFree86/Linux-x86_64/615.71.09/README/
  # openglenvvariables.html): "__GL_SHADER_DISK_CACHE (boolean) | Enables or disables the shader cache for direct
  # rendering." and "__GL_SHADER_DISK_CACHE_PATH (string) | Enables configuration of where shader caches are stored on
  # disk.", and "If __GL_SHADER_DISK_CACHE_PATH is unset, caches will be stored in $XDG_CACHE_HOME/nvidia/GLCache/ if
  # XDG_CACHE_HOME is set". That chapter documents them for the OpenGL driver and says nothing of Vulkan, whose driver
  # keeps a shader disk cache of its own beside an application's pipeline cache (NVIDIA's Vulkan driver notes,
  # 515.49.10: "Restored old shader disk cache behavior to remain enabled even if the app uses its own pipeline cache").
  # So both the path and XDG_CACHE_HOME name the job's own directory, and the line after the launch says whether
  # anything was written there: that, not this comment, is what labels a line "off". Metal reads none of them.
  local costenv=(PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1
                 PALLADION_GRAPH_COST=1 PALLADION_GPU_ARTIFACTS="$out" PALLADION_GRAPH_COST_DRIVER_CACHE="$driver"
                 __GL_SHADER_DISK_CACHE="$([ "$driver" = on ] && echo 1 || echo 0)" __GL_SHADER_DISK_CACHE_PATH="$dir"
                 XDG_CACHE_HOME="$dir" "$@")
  # The subshell's stderr joins the pipe, so the binary's stderr and the subshell's own report of a signal death both
  # pass the filter; `|| exit` keeps the subshell from becoming the binary, so it is the one to report.
  rm -f "$private/pid"
  (
    echo "== $executor no-validation"
    echo "graph-cost launch: $name"
    env "${costenv[@]}" sh -c "$launch_line" sh "$pidfile" "$private/pid" "${launch_bin:-$bin}" --gtest_filter="$filt" || exit "$?"
  ) 2>&1 | tee "$private/launch-raw" 9>&- | filter 9>&- | tee -a "$out/graph-cost.log" 9>&- || lrc=$?
  cat "$private/launch-raw" >> "$raw"
  # A warming launch's one test gives exactly one digest of what its dispatches wrote; the comparison below reads these.
  case "$filt" in
    *Warm*|*ColdCache*)
      local dg
      dg="$(grep -Eo 'warming, .*digest [0-9a-f]{16}' "$private/launch-raw" | grep -Eo '[0-9a-f]{16}$' || true)"
      if [ "$(grep -c . <<<"$dg" || true)" != 1 ]; then
        echo "run_graph_check.sh: launch '$name': $(grep -c . <<<"$dg" || true) digests of its dispatches, not one" >&2
        launch_failed
      else
        echo "$dg" >> "$private/digests"
      fi ;;
  esac
  [ "$lrc" = 0 ] || launch_failed
  # Between launches the pid file names this script, so a battery started in the gap refuses too.
  mine="$(cat "$private/pid" 2>/dev/null || true)"
  if [ -n "$mine" ] && [ "$(cat "$pidfile" 2>/dev/null || true)" = "$mine" ]; then echo "$$" > "$pidfile"; fi
  while read -r fam count; do
    ok="$(grep -c "^\[       OK \] $fam\." "$private/launch-raw" || true)"
    if [ "$ok" != "$count" ]; then
      echo "run_graph_check.sh: launch '$name': the cost family $fam completed $ok of its $count tests" >&2
      launch_failed
    fi
  done < "$private/launch-families"
  if [ "$executor" = vulkan ]; then
    local files
    files="$(find "$dir" -type f | wc -l | tr -d ' ')"
    if [ "$files" = 0 ]; then
      echo "graph-cost $executor launch '$name': the driver's cache directory (artifacts' $(basename "$dir")/) is" \
           "empty after it" | tee -a "$out/graph-cost.log"
    else
      echo "graph-cost $executor launch '$name': the driver's cache directory (artifacts' $(basename "$dir")/) holds" \
           "$files files after it$([ "$driver" = off ] && echo ": the driver did not honour its switch off")" |
        tee -a "$out/graph-cost.log"
    fi
  fi
}

# Judge mode: the judge's one launch, then out. Its record: whether the run held the machine's measurement lock (the
# variable tools/measure exports, its path not printed) and the load average either side of the launch.
if [ "$mode" = judge ]; then
  # Quiet, inside the lock, right before the binary starts.
  load1() { sysctl -n vm.loadavg 2>/dev/null | awk '{print $2}'; }
  quiet_load() { awk -v l="$1" 'BEGIN { exit !(l != "" && l + 0 < 4) }'; }
  wait_s="${PLD_JUDGE_LOAD_WAIT:-600}" waited=0
  l="$(load1)"
  until quiet_load "$l"; do
    if [ "$waited" -ge "$wait_s" ]; then
      echo "run_graph_check.sh: refused: one-minute load ${l:-unknown}, not below 4 after ${waited} s; nothing was measured" >&2
      exit 75
    fi
    sleep 10; waited=$((waited + 10)); l="$(load1)"
  done
  if pgrep -f 'Runner[.]Worker' >/dev/null; then
    echo "run_graph_check.sh: refused: another project's CI job runs here (Runner.Worker); nothing was measured" >&2; exit 75
  fi
  if pgrep -f 'tart [r]un' >/dev/null; then
    echo "run_graph_check.sh: refused: a CI VM runs here (tart run); nothing was measured" >&2; exit 75
  fi
  echo "run_graph_check.sh: quiet: one-minute load $l (waited ${waited} s), no Runner.Worker, no tart run" |
    tee -a "$out/graph-cost.log"
  loadavg() { if [ -r /proc/loadavg ]; then cut -d' ' -f1-3 /proc/loadavg; else sysctl -n vm.loadavg | tr -d '{}' | xargs; fi; }
  if [ -n "${PALLADION_MEASURE_LOCK_FILE-}" ]; then measured="under the measurement lock (tools/measure)"
  else measured="not under the measurement lock (tools/measure): no timed row"; fi
  echo "graph-cost judge: $measured; load average before $(loadavg)" | tee -a "$out/graph-cost.log"
  launch "the judge (case f)" "$judge" off
  echo "graph-cost judge: load average after $(loadavg)" | tee -a "$out/graph-cost.log"
  if [ "$(cat "$pidfile" 2>/dev/null || true)" = "$$" ]; then rm -f "$pidfile"; fi
  exit "$rc"
fi

# The archive arm's folder of Apple's shader cache: the user's cache directory as /usr/bin/getconf gives it, joined
# with the bundle identifier graph-cost-coldcache carries, and nothing else. The shared com.apple.metal folder at the
# top of the cache directory is never touched. PLD_GETCONF names a stand-in for this script's own test
# (run_graph_check_test.sh, as PLD_RUN_BATTERY does the battery), honoured only when what it answers lies inside the
# run's TMPDIR (the test's own tree); anything else refuses the arm. A lookup that fails or answers anything but one
# absolute path refuses the arm too.
apple_id=org.palladion.graph-cost-cold
apple_cache="" apple_cache_given="" apple_refused=""
# A failing command handed the cache directory says why on its stderr, which names the directory: each such stderr is
# captured into the run's private directory and printed beside the script's own message with the directory, in both
# forms (resolved, and as getconf gave it), replaced by "<cache dir>", longest first, as fixed strings.
scrub() {
  local text="$1" a="$apple_cache" b="${apple_cache_given%/}"
  if [ "${#b}" -gt "${#a}" ]; then local x="$a"; a="$b"; b="$x"; fi
  [ -z "$a" ] || text="${text//"$a"/<cache dir>}"
  [ -z "$b" ] || text="${text//"$b"/<cache dir>}"
  printf '%s' "$text"
}
# Prints the captured stderr of the command named $1, scrubbed, when it said anything.
said() {
  local e
  e="$(cat "$private/apple-err" 2>/dev/null || true)"
  [ -z "$e" ] || echo "run_graph_check.sh: $1 said: $(scrub "$e" | tr '\n' ' ')" | tee -a "$out/graph-cost.log" >&2
  : > "$private/apple-err"
}
if [ "$executor" = metal ]; then
  if apple_cache_given="$("${PLD_GETCONF:-/usr/bin/getconf}" DARWIN_USER_CACHE_DIR 2>/dev/null)" &&
     [[ "$apple_cache_given" == /* && "$apple_cache_given" != *$'\n'* ]]; then
    # Resolved physically once (no symlink or .. left in it), and every later check and removal uses that path.
    apple_cache="$(cd -P -- "$apple_cache_given" 2>"$private/apple-err" && pwd -P || true)"
    [ -n "$apple_cache" ] && [ "$apple_cache" != / ] || { apple_refused="the user's cache directory could not be resolved"; said cd; }
    if [ -z "$apple_refused" ] && [ -n "${PLD_GETCONF-}" ]; then
      t="$(cd -P -- "${TMPDIR:-/nonexistent}" 2>/dev/null && pwd -P || true)"
      [[ -n "$t" && "$t" != / && "$apple_cache" == "$t"/* ]] ||
        apple_refused="a stand-in for getconf answered outside the run's TMPDIR"
    fi
  else
    apple_cache="" apple_refused="the user's cache directory could not be read from getconf"
  fi
fi
# The entries Apple's shader cache writes in a program's folder, by exact name, each a real directory (what the archive
# arm's folder held on the mini, 2026-12-12): com.apple.metal, its compiled functions and libraries; com.apple.metalfe,
# its front end's module cache; com.apple.gpuarchiver, the staging of a binary archive the layer's cache serialised.
# The binary is handed the same list (PALLADION_GRAPH_COST_APPLE_PARTS) for its open-file scan.
apple_parts=(com.apple.metal com.apple.metalfe com.apple.gpuarchiver)
is_apple_part() {
  local p
  for p in "${apple_parts[@]}"; do [ "$1" = "$p" ] && return 0; done
  return 1
}
# The checked delete, the one path by which anything of Apple's cache is removed (before each process of the arm and
# of the probe, after each, and by the EXIT trap): the identifier is the job's fixed one; the cache directory is an
# absolute path that exists; the folder is exactly that directory joined with the identifier; it is a real directory,
# not a link; and every entry in it is one of apple_parts by exact name and a real directory, not a link. Anything
# else refuses, naming every entry it refused (relative to the folder, top level only: they are in the job's own
# folder), and deletes nothing. Absent: nothing to do. Sets apple_emptied to what it removed.
remove_apple_folder() {
  local f="$apple_cache/$apple_id" p name refused="" kept=() n c
  apple_emptied=""
  if [ -n "$apple_refused" ]; then echo "run_graph_check.sh: $apple_refused; nothing removed" >&2; return 1; fi
  if [[ ! "$apple_id" =~ ^org\.palladion\.graph-cost-cold$ ]]; then
    echo "run_graph_check.sh: the archive arm's identifier is not the job's own; nothing removed" >&2; return 1
  fi
  if [[ "$apple_cache" != /* || ! -d "$apple_cache" || -L "$apple_cache" ]]; then
    echo "run_graph_check.sh: the user's cache directory could not be read as a real absolute directory; nothing removed" >&2
    return 1
  fi
  if [ ! -e "$f" ] && [ ! -L "$f" ]; then apple_emptied="nothing: the folder was absent"; return 0; fi
  if [ -L "$f" ] || [ ! -d "$f" ]; then
    echo "run_graph_check.sh: <cache dir>/$apple_id is not a real directory; nothing removed" >&2; return 1
  fi
  # Every top-level entry by name, NUL-separated so no name splits; the listing must succeed (a failed one is no
  # evidence the folder holds nothing else).
  if ! find "$f" -mindepth 1 -maxdepth 1 -print0 > "$private/apple-list" 2>"$private/apple-err"; then
    echo "run_graph_check.sh: <cache dir>/$apple_id could not be listed; nothing removed" >&2; said find; return 1
  fi
  while IFS= read -r -d '' p; do
    name="${p#"$f"/}"
    n="$(printf '%q' "$name" | tr '\n' ' ')"  # shell-quoted: two names never print alike, a newline is $'\n'
    if ! is_apple_part "$name"; then refused+="${refused:+, }$n (not an entry of Apple's cache)"
    elif [ -L "$p" ]; then refused+="${refused:+, }$n (a symbolic link)"
    elif [ ! -d "$p" ]; then refused+="${refused:+, }$n (not a directory)"
    else kept+=("$name"); fi
  done < "$private/apple-list"
  if [ -n "$refused" ]; then
    echo "run_graph_check.sh: <cache dir>/$apple_id holds what is not one of Apple's entries (${apple_parts[*]}, each" \
         "a real directory): $refused; nothing removed" | tee -a "$out/graph-cost.log" >&2
    return 1
  fi
  for n in "${apple_parts[@]}"; do  # what is removed, in the list's order
    [[ " ${kept[*]-} " == *" $n "* ]] || continue
    c="$(find "$f/$n" -type f 2>/dev/null | wc -l | tr -d ' ')" || c=""
    apple_emptied+="${apple_emptied:+, }$n (${c:-an unread number of} files)"
  done
  # Only the listed entries recursively, from inside the folder once its physical path is shown to be the checked one
  # (so a link swapped in since the checks is not followed: rm does not follow links below its argument); then the
  # folder itself by rmdir from its parent, which leaves it, and fails the arm, if anything else appeared there.
  # The folder is listed again there and every entry checked again (a link before anything that follows one): an entry
  # that appeared or changed since the first listing refuses, by name, before any is removed.
  if ! ( cd -P -- "$f" && [ "$(pwd -P)" = "$f" ] &&
         find . -mindepth 1 -maxdepth 1 -print0 > "$private/apple-relist" &&
         bad="" && while IFS= read -r -d '' n; do
           n="${n#./}"
           if [[ " ${kept[*]-} " != *" $n "* ]] || [ -L "$n" ] || [ ! -d "$n" ]; then bad+=" $(printf '%q' "$n")"; fi
         done < "$private/apple-relist" &&
         { [ -z "$bad" ] || { echo "entries changed since the checks:$bad" | tr '\n' ' ' >&2; exit 1; }; } &&
         for n in ${kept[@]+"${kept[@]}"}; do rm -rf -- "$n" || exit 1; done ) 2>"$private/apple-err"; then
    echo "run_graph_check.sh: <cache dir>/$apple_id's entries could not be removed from the checked folder;" \
         "nothing more removed" >&2
    said "cd or rm"
    return 1
  fi
  if ! ( cd -P -- "$apple_cache" && [ "$(pwd -P)" = "$apple_cache" ] && rmdir -- "$apple_id" ) 2>"$private/apple-err"; then
    echo "run_graph_check.sh: <cache dir>/$apple_id was not empty once Apple's entries went; left" >&2
    said "cd or rmdir"
    return 1
  fi
  apple_emptied="${apple_emptied:-no entry: the folder was empty}"
}
# The shared com.apple.metal folder at the top of the user's cache directory, listed for metadata only (each file's
# relative name, size and modification time; nothing read, written or removed) into the run's private directory, never
# printed or kept (it names other programs' cache files); the line gives only its count. Absent counts as an empty
# listing; a listing that fails is "unreadable". Sets shared_<when> to the count or "unreadable".
shared_listing() {
  local f="$apple_cache/com.apple.metal" n st=0
  : > "$private/shared-$1"
  if [ -n "$apple_refused" ]; then
    printf -v "shared_$1" unreadable
  elif [ -e "$f" ] && ! { [ -d "$f" ] && [ ! -L "$f" ]; }; then
    printf -v "shared_$1" unreadable
    echo "run_graph_check.sh: the shared com.apple.metal folder is not a real directory" >&2
  elif [ -e "$f" ] && ! { ( cd -P -- "$f" && find . -type f -exec stat -f '%N %z %m' {} + ) > "$private/shared-$1.raw" \
                             2>/dev/null || { st=$?; false; }; }; then
    # Its stderr may name other programs' cache files: only the command and its status are printed.
    printf -v "shared_$1" unreadable
    echo "run_graph_check.sh: the shared com.apple.metal folder's listing (cd and find) exited $st" |
      tee -a "$out/graph-cost.log" >&2
  elif [ -e "$f" ] && ! sort "$private/shared-$1.raw" > "$private/shared-$1"; then
    printf -v "shared_$1" unreadable
  else
    n="$(grep -c . "$private/shared-$1" || true)"
    printf -v "shared_$1" '%s' "$n"
  fi
  rm -f "$private/shared-$1.raw"
  echo "graph-cost $executor: the shared com.apple.metal folder (that folder only, not the shared com.apple.metalfe or" \
       "com.apple.gpuarchiver) $1 the archive arm: $(
    v="shared_$1"; [ "${!v}" = unreadable ] && echo "its listing could not be read" || echo "${!v} entries")$(
    [ "$1" = after ] && [ "$shared_before" != unreadable ] && [ "$shared_after" != unreadable ] &&
      { cmp -s "$private/shared-before" "$private/shared-after" && echo ", unchanged" || echo ", CHANGED"; })" |
    tee -a "$out/graph-cost.log"
}
# What Apple's cache left in the arm's folder after a process, read back from the disk: each entry's files and size.
# Sets apple_kb to com.apple.metal's size alone (the eviction probe's cache size); fails unless com.apple.metal exists
# and holds at least one file of some size, or if any entry cannot be read. With "record" as $2 it only prints.
apple_folder_line() {
  local f="$apple_cache/$apple_id" n files kb parts="" mfiles="" mkb="" bad=""
  apple_kb=0
  if [ "${2-}" = record ]; then
    if [ -L "$f" ] || { [ -e "$f" ] && [ ! -d "$f" ]; }; then
      echo "graph-cost $executor after $1: <cache dir>/$apple_id is not a real directory" | tee -a "$out/graph-cost.log"
      return 0
    fi
    if [ ! -e "$f" ]; then
      echo "graph-cost $executor after $1: <cache dir>/$apple_id is absent: Apple's cache wrote nothing there" |
        tee -a "$out/graph-cost.log"
      return 0
    fi
    for n in "${apple_parts[@]}"; do
      if [ -L "$f/$n" ] || { [ -e "$f/$n" ] && [ ! -d "$f/$n" ]; }; then parts+="${parts:+; }$n not a real directory"
      elif [ ! -e "$f/$n" ]; then parts+="${parts:+; }$n absent"
      else
        files="$(find "$f/$n" -type f 2>/dev/null | wc -l | tr -d ' ')" || files=""
        kb="$(du -sk "$f/$n" 2>/dev/null | awk '{print $1}')" || kb=""
        parts+="${parts:+; }$n ${files:-unreadable} files, ${kb:-unreadable} KB"
      fi
    done
    echo "graph-cost $executor after $1: <cache dir>/$apple_id holds $parts" | tee -a "$out/graph-cost.log"
    return 0
  fi
  if [ ! -d "$f/com.apple.metal" ] || [ -L "$f/com.apple.metal" ] || [ -L "$f" ]; then
    echo "run_graph_check.sh: after $1, <cache dir>/$apple_id/com.apple.metal does not exist: Apple's cache did not" \
         "use the arm's folder, so the arm's lines are unproven" | tee -a "$out/graph-cost.log" >&2
    return 1
  fi
  : > "$private/apple-err"
  for n in "${apple_parts[@]}"; do
    if [ -L "$f/$n" ] || { [ -e "$f/$n" ] && [ ! -d "$f/$n" ]; }; then
      parts+="${parts:+; }$n not a real directory"; bad=1; continue
    fi
    if [ ! -e "$f/$n" ]; then parts+="${parts:+; }$n absent"; continue; fi
    files="$(find "$f/$n" -type f 2>>"$private/apple-err" | wc -l | tr -d ' ')" || files=""
    kb="$(du -sk "$f/$n" 2>>"$private/apple-err" | awk '{print $1}')" || kb=""
    parts+="${parts:+; }$n ${files:-unreadable} files, ${kb:-unreadable} KB"
    [ "$n" != com.apple.metal ] || { mfiles="$files"; mkb="$kb"; }
  done
  [ ! -s "$private/apple-err" ] || { bad=1; said "find or du"; }
  if [ -n "$bad" ] || [[ ! "$mfiles" =~ ^[0-9]+$ || ! "$mkb" =~ ^[0-9]+$ || "$mfiles" = 0 || "$mkb" = 0 ]]; then
    echo "run_graph_check.sh: after $1, <cache dir>/$apple_id holds $parts: Apple's cache wrote nothing readable" \
         "in com.apple.metal, or an entry could not be read, so the arm's lines are unproven" |
      tee -a "$out/graph-cost.log" >&2
    return 1
  fi
  apple_kb="$mkb"
  echo "graph-cost $executor after $1: <cache dir>/$apple_id holds $parts" | tee -a "$out/graph-cost.log"
}

# A salt per arm (cost.cpp, salt.h): 32 bits from the kernel's random source, at least 0xF0000000 (no dispatch reaches
# it), so an arm's code is new to every cache; the processes of one arm that is about reuse across processes share it.
# Each is drawn in a checked assignment (a failed draw stops the run), checked for its form and new to the run.
drawn=" "
salt() {
  local r s
  for _ in 1 2 3 4; do
    r="$(od -An -N4 -tu4 /dev/urandom | tr -d ' \n')"
    [[ "$r" =~ ^[0-9]+$ ]] || { echo "run_graph_check.sh: no random salt could be drawn" >&2; return 1; }
    s="$(printf '%08x' $(( 0xF0000000 | (r & 0x0FFFFFFF) )))"
    [[ "$s" =~ ^f[0-9a-f]{7}$ && "$drawn" != *" $s "* ]] && { echo "$s"; return 0; }
  done
  echo "run_graph_check.sh: no new salt in four draws" >&2; return 1
}
: > "$private/digests"
cold="$(salt)"; drawn+="$cold "
launch "warming, caches off, salted" 'GraphCostWarm.*' off PALLADION_GRAPH_COST_SALT="$cold" PALLADION_GRAPH_COST_SALT_USE=new
for t in 1 4 8; do
  ts="$(salt)"; drawn+="$ts "
  launch "warming on $t threads, caches off, salted" "Threads/GraphCostWarmThreads.*/$t" off \
    PALLADION_GRAPH_COST_SALT="$ts" PALLADION_GRAPH_COST_SALT_USE=new
done
layer="$(salt)"; drawn+="$layer "; use=new
for n in first second third; do
  launch "warming, layer cache on, $n process, salted" 'GraphCostWarmCache.*' off \
    PALLADION_GRAPH_COST_PIPELINE_CACHE="$layer_cache" PALLADION_GRAPH_COST_LAUNCH="$n" \
    PALLADION_GRAPH_COST_SALT="$layer" PALLADION_GRAPH_COST_SALT_USE="$use"
  use=again
done
# The shipped code, twice: the first may find it in the system's or driver's cache from an earlier process on this
# machine, the second finds it there from the first.
launch "warming, caches off, unsalted" 'GraphCostWarm.*' off
launch "warming, caches off, unsalted again" 'GraphCostWarm.*' off
if [ "$executor" = metal ]; then
  # The text-to-library step alone (cost.cpp's GraphCostText, Metal only), on a salt of its own: the twelve modules'
  # Metal text compiled into libraries through a compiler of the binary's own, in Apple's shared folder. Beside the
  # salted caches-off whole above, it splits the front ends from the pipeline builds until N2's timers do.
  text="$(salt)"; drawn+="$text "
  launch "text to library alone, caches off, salted" 'GraphCostText.*' off \
    PALLADION_GRAPH_COST_SALT="$text" PALLADION_GRAPH_COST_SALT_USE=new
  # Its time, the eviction probe's yardstick for what a process paid again (the libraries alone, or more).
  text_ms="$(grep -Eo 'text to library alone: .* libraries in [0-9]+(\.[0-9]+)? ms' "$private/launch-raw" |
             grep -Eo '[0-9]+(\.[0-9]+)? ms$' | sed 's/ ms$//' || true)"
  [[ "$text_ms" =~ ^[0-9]+(\.[0-9]+)?$ ]] || text_ms=""
fi
if [ "$executor" = metal ]; then
  # The archive arm: Apple's cache empty, by a folder of graph-cost-coldcache's own (its bundle identifier) that is
  # emptied before each of its two processes, both on one salt: the layer's cache empty, then full.
  archive="$(salt)"; drawn+="$archive "
  archive_layer="$out/graph-cost-archive-layer-cache"
  rm -rf "$archive_layer"; mkdir -p "$archive_layer"
  echo "graph-cost $executor archive arm: Apple's cache folder <cache dir>/$apple_id (removed with every entry of" \
       "Apple's in it, ${apple_parts[*]}, before each of its processes and after the arm, each removal checked)" |
    tee -a "$out/graph-cost.log"
  shared_listing before
  apple_active=1  # the EXIT trap removes the folder, checked, if the run ends inside the arm
  halves=0
  for half in first second; do
    if ! remove_apple_folder; then rc=1; break; fi
    echo "graph-cost $executor archive arm, before its $half process: Apple's cache emptied, removed: $apple_emptied" |
      tee -a "$out/graph-cost.log"
    launch_bin="$coldbin" launch "warming, Apple's cache empty, layer cache $([ $half = first ] && echo empty || echo full), salted" \
      'GraphCostColdCache.*' off PALLADION_GRAPH_COST_PIPELINE_CACHE="$archive_layer" PALLADION_GRAPH_COST_LAUNCH="$half" \
      PALLADION_GRAPH_COST_APPLE_IDENTIFIER="$apple_id" PALLADION_GRAPH_COST_APPLE_PARTS="${apple_parts[*]}" \
      PALLADION_GRAPH_COST_SALT="$archive" \
      PALLADION_GRAPH_COST_SALT_USE="$([ $half = first ] && echo new || echo again)"
    [ -n "$launch_ok" ] || break
    apple_folder_line "the archive arm's $half process" || { rc=1; break; }
    if [ "$half" = first ]; then archive_bytes=$(( apple_kb * 1024 )); fi
    halves=$((halves + 1))
  done
  # Then the text-to-library step alone in the emptied folder, on a salt of its own: the front end's module is built
  # there, so its figure against the shared folder's above bounds what that build costs. Its folder is read back for
  # the record only (the step makes no pipeline, so com.apple.metal need not hold anything).
  if [ "$halves" = 2 ]; then
    if remove_apple_folder; then
      echo "graph-cost $executor archive arm, before its text-to-library process: Apple's cache emptied, removed:" \
           "$apple_emptied" | tee -a "$out/graph-cost.log"
      atext="$(salt)"; drawn+="$atext "
      launch_bin="$coldbin" launch "text to library alone, Apple's cache empty, salted" 'GraphCostText.*' off \
        PALLADION_GRAPH_COST_APPLE_PARTS="${apple_parts[*]}" PALLADION_GRAPH_COST_SALT="$atext" \
        PALLADION_GRAPH_COST_SALT_USE=new
      apple_folder_line "the archive arm's text-to-library process" record || true
    else
      rc=1
    fi
  fi
  if remove_apple_folder; then
    echo "graph-cost $executor archive arm, after its processes: Apple's cache emptied, removed: $apple_emptied" |
      tee -a "$out/graph-cost.log"
  else
    rc=1
  fi
  apple_active=""
  shared_listing after
fi
# The probe's small cache size is applied only behind both signals that Apple's cache was the arm's alone: every
# process of the arm held its cache files open in the arm's folder only (the binary's assertion; a failure of the arm),
# and the shared folder's listing did not change across the arm (a change is inconclusive, not a failure: another
# session's unbundled program may have written there).
probe_stop=""
if [ "$executor" = metal ]; then
  if [ "$rc" != 0 ]; then
    probe_stop="the archive arm failed (its open-file assertion that Apple's cache was the arm's alone, or another check)"
  elif [ "${archive_bytes:-0}" -le 0 ]; then
    echo "run_graph_check.sh: the archive arm left no size for the eviction probe" >&2; rc=1
    probe_stop="the archive arm left no size"
  elif [ "$shared_before" = unreadable ] || [ "$shared_after" = unreadable ]; then
    probe_stop="inconclusive: the shared com.apple.metal folder's listing could not be read"
  elif ! cmp -s "$private/shared-before" "$private/shared-after"; then
    probe_stop="inconclusive: the shared folder changed during the arm"
  fi
  [ -z "$probe_stop" ] || echo "graph-cost $executor eviction probe not run: $probe_stop" | tee -a "$out/graph-cost.log"
fi
if [ "$executor" = metal ] && [ -z "$probe_stop" ]; then
  # The eviction probe, the job's last warming arm: in the archive arm's folder only (the same binary and the same
  # checked delete), emptied once before its first process and kept between them, with MTL_SHADER_CACHE_SIZE, an
  # undocumented variable known from strings in the system's binaries and one third-party report, set for these five
  # processes alone to one and a half times what one salt's set left in the folder's com.apple.metal in this run (so one
  # set fits and two do not). A control first: salt C, then C again with nothing between. Then salt A, salt B, A again.
  # Readings: C again warm and A again cold, eviction shown; C again cold, the size keeps nothing (uninformative about
  # eviction); everything again warm, uninformative (no eviction at that size, or the variable not honoured). Each
  # again-process's time is also set against the text-to-library step's of this run, to say what it paid again.
  probe_bytes=$(( archive_bytes * 3 / 2 ))
  ec="$(salt)"; drawn+="$ec "; ea="$(salt)"; drawn+="$ea "; eb="$(salt)"; drawn+="$eb "
  echo "graph-cost $executor eviction probe: MTL_SHADER_CACHE_SIZE $probe_bytes (one and a half times the" \
       "$archive_bytes bytes the" \
       "archive arm's first process left in its folder's com.apple.metal; the variable and its unit are undocumented," \
       "known from strings in the system's binaries and one third-party report), in <cache dir>/$apple_id only" |
    tee -a "$out/graph-cost.log"
  probe_ms=()
  apple_active=1
  if remove_apple_folder; then
    echo "graph-cost $executor eviction probe: Apple's cache emptied before salt C, removed: $apple_emptied" |
      tee -a "$out/graph-cost.log"
    for step in "C $ec new" "C $ec again" "A $ea new" "B $eb new" "A $ea again"; do
      read -r which sv use <<<"$step"
      launch_bin="$coldbin" launch "eviction probe, salt $which$([ "$use" = again ] && echo " again")" 'GraphCostWarm.*' off \
        PALLADION_GRAPH_COST_SALT="$sv" PALLADION_GRAPH_COST_SALT_USE="$use" MTL_SHADER_CACHE_SIZE="$probe_bytes" \
        PALLADION_GRAPH_COST_APPLE_PARTS="${apple_parts[*]}"
      [ -n "$launch_ok" ] || break
      # One timing from the launch's own warming line, or the probe stops (and gives no verdict).
      t="$(grep -Eo 'warming, .*pipelines created in [0-9]+(\.[0-9]+)? ms' "$private/launch-raw" |
           grep -Eo '[0-9]+(\.[0-9]+)? ms$' | sed 's/ ms$//' || true)"
      if [[ ! "$t" =~ ^[0-9]+(\.[0-9]+)?$ ]]; then
        echo "run_graph_check.sh: the eviction probe's salt $which gave no single timing; no verdict" >&2; rc=1; break
      fi
      probe_ms+=("$t")
      # Read back for the record: a size that keeps nothing leaves the folder empty, which is the probe's reading. But
      # the folder or one of Apple's entries present and not a real directory stops the probe before another process
      # is given the small size (it could reach outside the folder).
      apple_folder_line "the eviction probe's salt $which$([ "$use" = again ] && echo " again")" record
      bad_path=""
      for n in "" "${apple_parts[@]}"; do
        q="$apple_cache/$apple_id${n:+/$n}"
        if [ -L "$q" ] || { [ -e "$q" ] && [ ! -d "$q" ]; }; then bad_path+=" <cache dir>/$apple_id${n:+/$n}"; fi
      done
      if [ -n "$bad_path" ]; then
        echo "run_graph_check.sh: after the eviction probe's salt $which, not a real directory:$bad_path; the probe stops" \
             "and no further process is given the small size" | tee -a "$out/graph-cost.log" >&2
        rc=1; break
      fi
    done
    if remove_apple_folder; then
      echo "graph-cost $executor eviction probe, after its processes: Apple's cache emptied, removed: $apple_emptied" |
        tee -a "$out/graph-cost.log"
    else
      rc=1
    fi
  else
    rc=1
  fi
  apple_active=""
  if [ "${#probe_ms[@]}" = 5 ] && [ "$rc" = 0 ]; then
    # warm: at most a fifth of its first process; cold: at least half; between: ambiguous.
    verdict="$(awk -v c1="${probe_ms[0]}" -v c2="${probe_ms[1]}" -v a1="${probe_ms[2]}" -v a2="${probe_ms[4]}" '
      function state(first, again) { return first <= 0 ? "none" : again <= 0.2 * first ? "warm" : again >= 0.5 * first ? "cold" : "between" }
      BEGIN {
        c = state(c1, c2); a = state(a1, a2)
        if (c == "none" || a == "none") print "no reading (a first process made its set in no time)"
        else if (c == "cold") print "C again cold: the size keeps nothing, uninformative about eviction"
        else if (c == "warm" && a == "cold") print "C again warm and A again cold: eviction shown at this size"
        else if (c == "warm" && a == "warm") print "everything again warm: uninformative (no eviction at this size, or the variable not honoured), not \"no eviction\""
        else print "C again " c ", A again " a ": ambiguous; the folder sizes above say what the cap kept"
      }')"
    # What an again-process paid, by the nearest of four references from this run: nothing (both found), the first
    # process less the text-to-library step (the pipelines alone), the text-to-library step (the libraries alone), the
    # first process (both). Named only when the nearest is less than half as far as the next nearest; otherwise, or with
    # no text step or a first process not above it, unresolved. Separate from the warm/cold reading above.
    paid() {
      awk -v t="$1" -v first="$2" -v text="${text_ms:-}" 'BEGIN {
        if (text == "" || first <= text) { printf "unresolved: no text-to-library time, or the first process not above it\n"; exit }
        r[1] = 0; l[1] = "both found"
        r[2] = first - text; l[2] = "the pipelines paid again, the libraries found"
        r[3] = text; l[3] = "the libraries paid again, the pipelines found"
        r[4] = first; l[4] = "libraries and pipelines paid again"
        b = 0; d1 = -1; d2 = -1
        for (i = 1; i <= 4; i++) {
          d = t - r[i]; if (d < 0) d = -d
          if (d1 < 0 || d < d1) { d2 = d1; d1 = d; b = i } else if (d2 < 0 || d < d2) d2 = d
        }
        printf "against the text step %s ms and the first process %s ms: ", text, first
        if (d1 <= 0.5 * d2) print l[b]; else print "unresolved"
      }'
    }
    echo "graph-cost $executor eviction probe: salt C ${probe_ms[0]} ms, C again ${probe_ms[1]} ms ($(paid "${probe_ms[1]}" "${probe_ms[0]}"));" \
         "salt A ${probe_ms[2]} ms, salt B ${probe_ms[3]} ms, A again ${probe_ms[4]} ms ($(paid "${probe_ms[4]}" "${probe_ms[2]}")):" \
         "$verdict" | tee -a "$out/graph-cost.log"
  fi
fi
if [ "$executor" = vulkan ]; then
  # NVIDIA's disk cache on, in the job's own directory: salted code into the empty directory and again from what that
  # filled, then the shipped code twice the same way; each launch's line says whether the directory holds anything.
  driven="$(salt)"; drawn+="$driven "
  launch "warming, driver cache on, empty directory, salted" 'GraphCostWarm.*' on \
    PALLADION_GRAPH_COST_SALT="$driven" PALLADION_GRAPH_COST_SALT_USE=new
  launch "warming, driver cache on, the directory the previous launch filled, salted" 'GraphCostWarm.*' on \
    PALLADION_GRAPH_COST_SALT="$driven" PALLADION_GRAPH_COST_SALT_USE=again
  launch "warming, driver cache on, unsalted" 'GraphCostWarm.*' on
  launch "warming, driver cache on, unsalted again" 'GraphCostWarm.*' on
fi
# Every warming launch ran the job and the coverage runs through its own pipelines: what they wrote is the same bytes
# whatever the salt (a salt changes no dispatch's result), so one digest across them all, or the run fails by name.
digests="$(sort "$private/digests" | uniq -c || true)"
if [ -z "$digests" ]; then
  echo "run_graph_check.sh: no warming launch gave the digest of its dispatches" >&2; rc=1
elif [ "$(wc -l <<<"$digests" | tr -d ' ')" != 1 ]; then
  echo "run_graph_check.sh: the warming launches' dispatches differ in what they wrote (count, digest):" \
    $(tr -s ' \n' ' ' <<<"$digests") >&2
  rc=1
else
  echo "graph-cost $executor warming: every launch's dispatches wrote the same bytes (digest $(awk '{print $2}' <<<"$digests"), $(awk '{print $1}' <<<"$digests") launches)" |
    tee -a "$out/graph-cost.log"
fi
if [ "$executor" = metal ]; then
  # The offline arm: the salted class's Metal text on a salt of its own, compiled as a build would (serially, which
  # compares with the text-to-library step; then every module at once, what a build pays), then loaded from data in a
  # process of its own, beside the text-to-library step's time from this run.
  offline_tools
  setting="${metal_settings[0]}"
  if [ -n "$offline_refused" ]; then
    echo "run_graph_check.sh: $offline_refused; the offline arm does not run" >&2; rc=1
  elif [ -n "$offline_missing" ]; then
    echo "graph-cost $executor offline arm not run: this host lacks $offline_missing" | tee -a "$out/graph-cost.log"
  else
    offline="$(salt)"; drawn+="$offline "
    if ! std_probe "$setting"; then
      echo "graph-cost $executor offline arm, setting $setting ($(std_words "$setting")): refused by the compiler (an" \
           "empty kernel under it): $probe_error; nothing compiled or loaded" | tee -a "$out/graph-cost.log"
    elif offline_write "$offline" "$private/msl"; then
      offline_compile "$private/msl" "$private/offline-serial" "$setting" serial
      serial_ms="$offline_ms" serial_error="$offline_error"
      offline_compile "$private/msl" "$private/offline-parallel" "$setting" parallel
      parallel_ms="$offline_ms"
      if [ -n "$serial_error$offline_error" ]; then
        echo "run_graph_check.sh: the offline arm's libraries, setting $setting ($(std_words "$setting")), did not" \
             "build: ${serial_error:-$offline_error}; nothing loaded" | tee -a "$out/graph-cost.log" >&2
        rc=1
      else
        echo "graph-cost $executor offline compile: $offline_version; metal -c ${offline_flags[*]}" \
             "$(std_words "$setting"), then metallib, each module apart: the twelve salted modules' Metal text to 12" \
             "metallibs serially in $serial_ms ms ($(awk -v t="$serial_ms" 'BEGIN { printf "%.1f", t / 12 }') ms" \
             "each), and with all twelve at once in $parallel_ms ms; salt $offline" | tee -a "$out/graph-cost.log"
        launch "library from data, salted" 'GraphCostOffline.*' off \
          PALLADION_GRAPH_COST_METALLIB_DIR="$private/offline-serial" PALLADION_GRAPH_COST_SALT="$offline" \
          PALLADION_GRAPH_COST_SALT_USE=new
        load_ms="$(grep -Eo 'library from data: .* libraries in [0-9]+(\.[0-9]+)? ms' "$private/launch-raw" |
                   grep -Eo '[0-9]+(\.[0-9]+)? ms$' | sed 's/ ms$//' || true)"
        [[ "$load_ms" =~ ^[0-9]+(\.[0-9]+)?$ ]] || load_ms=""
        echo "graph-cost $executor offline against text: the load from data ${load_ms:-(no time)}${load_ms:+ ms}" \
             "where the text-to-library step took ${text_ms:-(no time)}${text_ms:+ ms} in this run; the compile," \
             "$serial_ms ms serially or $parallel_ms ms all at once, is paid when the libraries are built" |
          tee -a "$out/graph-cost.log"
      fi
    else
      rc=1
    fi
  fi
fi
launch "the kernels" 'Sizes/GraphCost.*' off
launch "the memory arms" 'GraphCostMemory.*' off
launch "the runs (L8)" 'Sizes/GraphCostRuns.*' off
launch "the judge (case f)" "$judge" off
if [ "$(cat "$pidfile" 2>/dev/null || true)" = "$$" ]; then rm -f "$pidfile"; fi
exit "$rc"
