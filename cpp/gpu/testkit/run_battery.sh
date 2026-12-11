#!/usr/bin/env bash
# Runs a GPU test binary of the layer over every executor of this host (palladion/gpu/testkit.h): one process per
# executor, each under its validation, its artifacts (the capability manifest, logs) under <out>/<executor>/. Run from
# the checkout root inside tools/env.
#   cpp/gpu/testkit/run_battery.sh <binary> <out> [gtest arguments...]
# GTEST_FILTER, when set, picks the cases on every executor (gpu-fuzz).
#
# It refuses to start while an earlier battery process of its own is alive: on an Apple GPU a process the watchdog
# aborted can stay in its exiting state, holding the GPU, for many minutes, and nothing should queue work behind it.
# It sets PALLADION_GPU_MUTATIONS=1, so the battery may make the devices its negative controls need; every kernel those
# run carries the mutation-safe mark, and a mutated device on an Apple GPU refuses the rest itself (the hang rule).
set -euo pipefail
bin="${1:?usage: run_battery.sh <binary> <out> [gtest arguments...]}"
out="${2:?usage: run_battery.sh <binary> <out> [gtest arguments...]}"
shift 2
[ -x "$bin" ] || { echo "run_battery.sh: no test binary at $bin (build it first)" >&2; exit 2; }
mkdir -p "$out"

# The pid of the battery process now running, for the next run's refusal. One file per user on the host: every
# checkout's battery shares the GPU.
lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid"
if [ -f "$lock" ]; then
  old="$(cat "$lock" 2>/dev/null || true)"
  if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then
    echo "run_battery.sh: an earlier battery process (pid $old, $(ps -o comm= -p "$old" 2>/dev/null || echo '?')) has" \
         "not gone; refusing to start behind it" >&2
    exit 3
  fi
fi

export PALLADION_REQUIRE_GPU=1 PALLADION_GPU_MUTATIONS=1 PALLADION_GPU_ARTIFACTS="$out"
rc=0
# run <executor> [VAR=value...] -- [arguments...]: one process, its pid in the lock while it runs.
run() {
  local executor="$1"
  shift
  local vars=()
  while [ "$#" -gt 0 ] && [ "$1" != "--" ]; do vars+=("$1"); shift; done
  [ "$#" -gt 0 ] && shift
  echo "== $executor ${vars[*]:-}"
  env PALLADION_GPU_EXECUTOR="$executor" ${vars[@]+"${vars[@]}"} "$bin" "$@" &
  local pid=$!
  echo "$pid" > "$lock"
  wait "$pid" || rc=1
  rm -f "$lock"
}

if [ "$(uname -s)" = Darwin ]; then
  # Metal reads its validation switches when the process starts.
  run metal MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert -- "$@"
  # The pipeline cache is off under shader validation (an archive of instrumented pipelines does not load again), so
  # its case runs again under the debug layer alone (C1 FD2's exception). Not when a GTEST_FILTER picks the cases.
  if [ -z "${GTEST_FILTER:-}" ]; then
    run metal MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert PALLADION_GPU_API_VALIDATION_ONLY=1 \
      -- --gtest_filter='PipelineCache.*:Facts.*' "$@"
  fi
  # Vulkan on macOS is KosmicKrisp, the pre-flight driver.
  if [ -n "${PALLADION_KOSMICKRISP_ICD:-}" ]; then
    run kosmickrisp VK_DRIVER_FILES="$PALLADION_KOSMICKRISP_ICD" -- "$@"
  else
    echo "run_battery.sh: PALLADION_KOSMICKRISP_ICD is not set: the pre-flight cannot run" >&2
    rc=1
  fi
else
  run vulkan -- "$@"
fi
exit "$rc"
