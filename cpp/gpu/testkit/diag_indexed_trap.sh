#!/usr/bin/env bash
# Scratch, not for main: the mini's diagnostic window for gpu-indexed's Metal trap (run 20261219-152147-c12-n2-indexed-
# gate-aad744c-84907). Run from the checkout root inside tools/env (tools/gate hold mac --timeout 20 -- '<this>').
# Builds the battery alone, then Differential.DerivedEqualsOracleOnOneThread on Metal, warmed, seeds 25..1024, with a
# line per seed and device (PALLADION_DIFFERENTIAL_SEED_LINES) and the trap reporter (PALLADION_GPU_TRAP_REPORT), in
# four arms, each to its end or its trap:
#   A  indexed 0,  the failing run's validation (MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1, errors as assertions)
#   B  indexed 33, the same validation (the failing run's arm)
#   C  indexed 33, API validation only (no shader validation)
#   D  indexed 33, no validation
# A and B go through run_battery.sh (its environment, pid lock and crash-report copy); C and D run the binary with the
# same exports. Any crash report the window writes is copied into the artifacts.
set -uo pipefail
out="${PALLADION_ARTIFACTS:-build/diag-indexed-trap}"
mkdir -p "$out"
stamp="$out/.stamp"
: > "$stamp"
echo "=== diag: head $(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD 2>/dev/null), $(date -u +%H:%M:%SZ)"
cmake --preset release > "$out/configure.log" 2>&1 || { echo "=== diag: configure failed"; tail -20 "$out/configure.log"; exit 1; }
cmake --build --preset release --target pld_gpu_battery ${PALLADION_BUILD_LOAD:+-- -l $PALLADION_BUILD_LOAD} \
  > "$out/build.log" 2>&1 || { echo "=== diag: build failed"; grep -m20 -E "error" "$out/build.log"; exit 1; }
echo "=== diag: built, $(date -u +%H:%M:%SZ)"
bin=build/release/cpp/gpu/tests/pld_gpu_battery
F='Differential.DerivedEqualsOracleOnOneThread'
window=(PALLADION_DIFFERENTIAL_FIRST_SEED=25 PALLADION_DIFFERENTIAL_SEEDS=1000 PALLADION_DIFFERENTIAL_SEED_LINES=1
        PALLADION_GPU_TRAP_REPORT=1)
# What run_battery.sh exports, for the direct arms.
exports=(PALLADION_GPU_EXECUTOR=metal PALLADION_REQUIRE_GPU=1 PALLADION_GPU_MUTATIONS=1 PALLADION_GPU_EXECUTOR_RUNS_KERNELS=1
         PALLADION_GPU_DELIVERY_LINES=1 PALLADION_GPU_SCHED_TESTS=1)
# arm <name> <command...>: its whole log in <out>/<name>.log; printed: its last seed lines, every trap-report line,
# gtest's verdict, the exit.
arm() {
  local name="$1" status=0
  shift
  echo "=== diag arm $name, $(date -u +%H:%M:%SZ): $*"
  "$@" > "$out/$name.log" 2>&1 || status=$?
  grep -E '^\[seed\]' "$out/$name.log" | tail -4
  grep -E '^\[trap-report\]|^[0-9]+ +[^ ]+ +0x|Trace/BPT|failed assertion|Failure|\[  (PASSED|FAILED) |\[       OK \]|exit|crash report' \
    "$out/$name.log" | head -60
  echo "=== diag arm $name: exit $status, $(grep -c '^\[seed\]' "$out/$name.log") seed lines, $(date -u +%H:%M:%SZ)"
}
arm A env "${window[@]}" PALLADION_DIFFERENTIAL_INDEXED=0 PALLADION_BATTERY_EXECUTORS=metal GTEST_FILTER="$F" \
  cpp/gpu/testkit/run_battery.sh "$bin" "$out/A"
arm B env "${window[@]}" PALLADION_DIFFERENTIAL_INDEXED=33 PALLADION_BATTERY_EXECUTORS=metal GTEST_FILTER="$F" \
  cpp/gpu/testkit/run_battery.sh "$bin" "$out/B"
arm C env -u MTL_SHADER_VALIDATION "${window[@]}" "${exports[@]}" PALLADION_GPU_ARTIFACTS="$out/C" \
  PALLADION_DIFFERENTIAL_INDEXED=33 MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert "$bin" --gtest_filter="$F"
arm D env -u MTL_DEBUG_LAYER -u MTL_SHADER_VALIDATION -u MTL_DEBUG_LAYER_ERROR_MODE "${window[@]}" "${exports[@]}" \
  PALLADION_GPU_ARTIFACTS="$out/D" PALLADION_DIFFERENTIAL_INDEXED=33 PALLADION_GPU_NO_VALIDATION=1 "$bin" --gtest_filter="$F"
# Crash reports written since the window began (user paths cut, as run_battery.sh cuts them).
n=0
while IFS= read -r f; do
  sed -E -e 's#(\\?/)(Users|home)\\?/[^/\\"[:space:]]+#~#g' \
    -e 's#"(crashReporterKey|sleepWakeUUID|bootSessionUUID)" *: *"[^"]*"#"\1" : "<cut>"#g' "$f" > "$out/$(basename "$f")"
  n=$((n + 1))
done < <(find "$HOME/Library/Logs/DiagnosticReports" -maxdepth 1 -name 'pld_gpu_battery-*.ips' -newer "$stamp" 2>/dev/null)
echo "=== diag: $n crash report(s) copied, $(date -u +%H:%M:%SZ)"
