#!/usr/bin/env bash
# The native indexed draw's hardware run (gpu-indexed, ci/jobs.d/n2.toml), on every executor of the host. Run from the
# checkout root inside tools/env:
#   cpp/gpu/testkit/run_indexed.sh <pld_gpu_battery> <out>
# Three steps, each printing the head, its exit status, and its log's [indexed] and [gpu-battery] lines (the device
# and driver as the device reports them, the validation it reports, the words compared and the mismatched rounds); each
# whole log is <out>/<step>.log.
#  1. validated: the indexed cases (Indexed.*, Differential.Indexed*) under each executor's validation (run_battery.sh,
#     which picks the executors). A failure here stops the run.
#  2. unvalidated: the same cases on the same executors without validation (Metal's switches cleared; Vulkan's layer
#     switches cleared and its implicit layers disabled), one process each, under the battery's pid lock.
#  3. the fuzz arm, a third of the direct draws natively indexed (PALLADION_DIFFERENTIAL_INDEXED=33), under validation:
#     gpu-fuzz's warmed window (25..1024) over the cases that take the share (DerivedEqualsOracleOnOneThread,
#     OnManyThreads, IndexedDerivedEqualsOracleAndItsPlainTwin), then gpu-fuzz-fresh's fresh-memory window (1..1024) as
#     that job runs it. gpu-fuzz's other two cases, SuccessiveGraphsGiveTheBytesOfOneGraph and
#     AProductsReadersGiveTheSameBytesInEachState, are not run here: they build their graphs without the share, so they
#     repeat the base's work seed for seed (gpu-fuzz runs them), and over the window they cost an L4 more than an hour.
# A step passes only when its lines show what it ran: in steps 1 and 2, each executor's repeated same-submission case
# compared under the validation the step asks for with no round mismatched (so a battery that selected no indexed case,
# or a device whose validation is not what the step asks, fails it); in step 3, each executor's indexed share, and in the
# warmed window its non-zero count of indexed draws (the fresh-memory case prints no count).
# The exit is the first non-zero step's. PALLADION_BATTERY_EXECUTORS selects executors as for run_battery.sh (lavapipe
# on a host with no GPU). PALLADION_INDEXED_WARM_SEEDS and PALLADION_INDEXED_FRESH_SEEDS shorten step 3's windows (the
# jobs' 1000 seeds from 25 and 1024 from 1 by default; the fresh chunk is min(64, seeds)), for a check of the script.
set -uo pipefail
bin="${1:?usage: run_indexed.sh <pld_gpu_battery> <out>}"
out="${2:?usage: run_indexed.sh <pld_gpu_battery> <out>}"
[ -x "$bin" ] || { echo "run_indexed.sh: no test binary at $bin (build it first)" >&2; exit 2; }
here="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$out"
filter='Indexed.*:Differential.Indexed*'
# What the checkout carries: a gate's or tools/on's sync names it in .pld-sync-commit; a git checkout, its HEAD.
head="$(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD 2>/dev/null || echo unknown)${PALLADION_GATE_RUN_ID:+, run $PALLADION_GATE_RUN_ID}"
# The validated steps' own opt-outs (testkit::options), should anything have set them.
validated=(env -u PALLADION_GPU_NO_VALIDATION -u PALLADION_GPU_API_VALIDATION_ONLY)
rc=0
failed() { [ "$rc" != 0 ] || rc="${1:-1}"; }

# step <name> <command...>: the command's output to <out>/<name>.log; its exit status, and the lines that carry the
# result, printed.
step() {
  local name="$1" log="$out/$1.log" status=0
  shift
  echo "=== gpu-indexed $name, head $head: $*"
  "$@" > "$log" 2>&1 || status=$?
  grep -E '\[indexed\]|\[gpu-battery\] [a-z-]+: (device |[0-9]+% of direct draws)|\[gpu-battery\] [a-z-]+(, [a-z ]+)?: validation|\[gpu-battery\] [a-z-]+, indexed|\[gpu-fuzz\] [a-z-]+: fresh-memory, seeds|FAIL seed|^(\[[^]]*\] )?== |run_battery\.sh:|run_fuzz_parallel\.sh:|run_indexed\.sh:|\[  (PASSED|FAILED) ' "$log"
  echo "=== gpu-indexed $name: exit $status (head $head; log <out>/$name.log)"
  [ "$status" = 0 ] || failed "$status"
  return "$status"
}

# compared <step> <validation pattern> <executors...>: each executor's repeated case compared, under that validation,
# with no round mismatched.
compared() {
  local name="$1" validation="$2" e ok=0
  shift 2
  for e in "$@"; do
    grep -qE "^\[indexed\] $e, repeated same-submission upload: validation $validation.*, 0 mismatched \(0 words\), 0 drew" \
      "$out/$name.log" && continue
    echo "run_indexed.sh: $name: no line shows $e's repeated case compared under validation ${validation%%[ ;]*} with no" \
      "round mismatched"
    ok=1
  done
  [ "$ok" = 0 ] || failed
  return "$ok"
}

# 1. Validated.
step validated "${validated[@]}" GTEST_FILTER="$filter" "$here/run_battery.sh" "$bin" "$out/validated"
executors="$(grep -oE '^== [a-z]+' "$out/validated.log" | awk '{print $2}' | sort -u | tr '\n' ' ')"
if [ -z "$executors" ]; then
  echo "run_indexed.sh: validated: no executor ran"
  failed
fi
if [ "$rc" != 0 ] || ! compared validated 'ON \(' $executors; then
  echo "=== gpu-indexed: the validated step failed; the unvalidated step and the fuzz arm do not run"
  exit "$rc"
fi

# 2. Unvalidated: the executors step 1 ran, the binary run directly (run_battery.sh's unvalidated arm runs only its cost
# cases, and its Metal runs set the validation switches), each under the battery's pid lock as run_battery.sh keeps it.
lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid"
guarded() {
  local old pid status=0
  old="$(cat "$lock" 2>/dev/null || true)"
  if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then
    echo "run_indexed.sh: an earlier battery process (pid $old) has not gone; refusing to start behind it"
    return 3
  fi
  "$@" &
  pid=$!
  echo "$pid" > "$lock"
  trap 'kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; rm -f "$lock"; exit 143' TERM INT
  wait "$pid" || status=$?
  trap - TERM INT
  rm -f "$lock"
  return "$status"
}
unvalidated() {
  local e status=0 report icd
  for e in $executors; do
    local vars=(PALLADION_GPU_EXECUTOR="$e" PALLADION_GPU_NO_VALIDATION=1 PALLADION_REQUIRE_GPU=1
                PALLADION_GPU_EXECUTOR_RUNS_KERNELS=1 PALLADION_GPU_ARTIFACTS="$out/unvalidated/$e"
                VK_LOADER_LAYERS_DISABLE='~implicit~')
    case "$e" in
      metal | vulkan) ;;
      kosmickrisp | lavapipe)
        icd="PALLADION_$(tr a-z A-Z <<<"$e")_ICD"
        [ -n "${!icd:-}" ] || { echo "run_indexed.sh: $icd is not set: $e cannot run"; status=1; continue; }
        vars+=(VK_DRIVER_FILES="${!icd}")
        [ "$e" = lavapipe ] && [ -n "${PALLADION_LAVAPIPE_LIBRARY_PATH:-}" ] &&
          vars+=(LD_LIBRARY_PATH="$PALLADION_LAVAPIPE_LIBRARY_PATH${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}")
        ;;
      *) echo "run_indexed.sh: '$e' is not an executor"; status=1; continue ;;
    esac
    mkdir -p "$out/unvalidated/$e"
    report="$out/unvalidated/$e/report.xml"
    rm -f "$report"
    echo "== $e PALLADION_GPU_NO_VALIDATION=1"
    guarded env -u MTL_DEBUG_LAYER -u MTL_SHADER_VALIDATION -u MTL_DEBUG_LAYER_ERROR_MODE \
      -u PALLADION_GPU_API_VALIDATION_ONLY -u VK_INSTANCE_LAYERS -u VK_LOADER_LAYERS_ENABLE -u VK_LOADER_LAYERS_ALLOW \
      "${vars[@]}" "$bin" --gtest_filter="$filter" --gtest_output="xml:$report" || status=1
    if [ -f "$report" ] && grep -q "this executor runs no kernels" "$report"; then
      echo "run_indexed.sh: $e runs kernels, and a case skipped as on a device that runs none (see $report)"
      status=1
    fi
  done
  return "$status"
}
step unvalidated unvalidated
compared unvalidated 'off;' $executors

# 3. The fuzz arm, validated, in n2.toml's order: gpu-fuzz's warmed window over the cases that take the share, then
# gpu-fuzz-fresh's line.
# shown <step> <what> <pattern>: each executor's line of the pattern (its "@" the executor) is in the step's log.
shown() {
  local name="$1" what="$2" pattern="$3" e ok=0
  for e in $executors; do
    grep -qE "${pattern//@/$e}" "$out/$name.log" && continue
    echo "run_indexed.sh: $name: no line shows $e's $what"
    ok=1
  done
  [ "$ok" = 0 ] || failed
  return "$ok"
}
share='\[gpu-battery\] @: 33% of direct draws natively indexed'
step fuzz-warm "${validated[@]}" PALLADION_DIFFERENTIAL_INDEXED=33 \
  GTEST_FILTER="Differential.DerivedEqualsOracle*:Differential.IndexedDerivedEqualsOracleAndItsPlainTwin" \
  PALLADION_DIFFERENTIAL_FIRST_SEED=25 PALLADION_DIFFERENTIAL_SEEDS="${PALLADION_INDEXED_WARM_SEEDS:-1000}" \
  "$here/run_battery.sh" "$bin" "$out/fuzz-warm"
shown fuzz-warm "indexed share" "$share"
shown fuzz-warm "count of indexed draws, above zero" '\[gpu-battery\] @, indexed: [1-9][0-9]* indexed draws over the window'
fresh="${PALLADION_INDEXED_FRESH_SEEDS:-1024}"
step fuzz-fresh "${validated[@]}" PALLADION_DIFFERENTIAL_INDEXED=33 GTEST_FILTER="Differential.FreshMemory" \
  PALLADION_DIFFERENTIAL_FRESH=1 PALLADION_DIFFERENTIAL_FIRST_SEED=1 PALLADION_DIFFERENTIAL_SEEDS="$fresh" \
  PALLADION_DIFFERENTIAL_CHUNK="$((fresh < 64 ? fresh : 64))" "$here/run_battery.sh" "$bin" "$out/fuzz-fresh"
shown fuzz-fresh "indexed share" "$share"
shown fuzz-fresh "fresh-memory window with no failing graph" '\[gpu-fuzz\] @: fresh-memory, seeds [0-9]+\.\.[0-9]+: [0-9]+ graphs, 0 failing'
echo "=== gpu-indexed: exit $rc (head $head)"
exit "$rc"
