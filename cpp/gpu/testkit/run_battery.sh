#!/usr/bin/env bash
# Runs a GPU test binary of the layer over every executor of this host (palladion/gpu/testkit.h): one process per
# executor, each under its validation, its artifacts (the capability manifest, logs) under <out>/<executor>/. Run from
# the checkout root inside tools/env.
#   cpp/gpu/testkit/run_battery.sh <binary> <out> [gtest arguments...]
# GTEST_FILTER, when set, picks the cases on every executor (gpu-fuzz). Without one, the battery ends with the cost run:
# the bump helper's forms and the encoder boundaries timed without validation, and the steady loop's driver calls
# (BumpCost.*, EncoderCost.*, UploadCost.*, SteadyFrame.*, PipelinedRate.*; Metal, and the host's Vulkan GPU). An executor whose
# validated pass failed gets no cost run (it says "skipped", and the job fails): a fault the debug layer turned into an
# assertion is undefined behaviour on the GPU without it.
# PALLADION_GPU_HANG_TESTS=1 runs the GpuHang cases alone instead (gpu-hang): Metal without validation, macOS only,
# refused under a selection without metal. PALLADION_GPU_FRAME_CHURN=1 runs the FrameChurn case alone instead
# (gpu-frame-churn), macOS only: a validated arm (Metal under the validated pass's switches, zombies off), then an
# unvalidated arm (the switches cleared, NSZombieEnabled as the job line sets it); the exit is the first non-zero status
# of the two, each printed.
# PALLADION_GPU_PIPELINED_RATE=1 runs the PipelinedRate cases alone instead (gpu-pipelined-rate, timed): on each
# executor of the host but lavapipe, one pass of them under its validation, then, only if that passed, the cost run of
# them without validation (PALLADION_GPU_COST=1 PALLADION_GPU_NO_VALIDATION=1), PALLADION_GPU_RATE_REPEATS repetitions
# (5 by default). The environment reaches the test process, PALLADION_GPU_RATE_* and a rule candidate's variable
# included.
# After a Metal process exits non-zero (every Metal pass, FrameChurn's and GpuHang's included), the newest crash report
# macOS wrote for that pid since the process started (<binary's name>-*.ips in ~/Library/Logs/DiagnosticReports, or
# PALLADION_GPU_CRASH_REPORTS) is copied, user paths cut, to <out>/metal/crash-reports/. The log gets one line naming
# the copy, never the report. After a signal's exit it waits up to PALLADION_GPU_CRASH_REPORT_WAIT_S seconds (30) for
# the report to be written; after a plain failing exit it looks once.
# PALLADION_LAVAPIPE_ICD adds lavapipe when it names a file (below).
# PALLADION_BATTERY_EXECUTORS (a comma-separated list of metal, kosmickrisp, vulkan, lavapipe) runs only those, so a
# job on a host with no GPU runs lavapipe alone and its exit is that arm's; unset, every executor of the host runs.
#
# It refuses to start while an earlier battery process of its own is alive: on an Apple GPU a process the watchdog
# aborted can stay in its exiting state, holding the GPU, for many minutes, and nothing should queue work behind it.
# It sets PALLADION_GPU_MUTATIONS=1, so the battery may make the devices its negative controls need. On an Apple GPU a
# mutated device runs only what keeps the hang rule and refuses the rest itself: pipelines from modules with the
# mutation-safe mark, Native passes whose recording call declares them mutation-safe (NativeSafety), and indirect
# arguments only from Stream slots.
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

# The executors this host can run, and the selection (a name the host cannot run, or a selection that names none,
# fails by name: a job that ran nothing must not pass).
if [ "$(uname -s)" = Darwin ]; then hostExecutors=" metal kosmickrisp lavapipe "; else hostExecutors=" vulkan lavapipe "; fi
selected="${PALLADION_BATTERY_EXECUTORS-}"
only=""
if [ -n "${PALLADION_BATTERY_EXECUTORS+x}" ]; then
  for e in ${selected//,/ }; do
    case "$e" in metal|kosmickrisp|vulkan|lavapipe) ;;
      *) echo "run_battery.sh: PALLADION_BATTERY_EXECUTORS names '$e', not an executor" >&2; exit 2 ;; esac
    [[ "$hostExecutors" == *" $e "* ]] ||
      { echo "run_battery.sh: PALLADION_BATTERY_EXECUTORS names '$e', which this host cannot run" >&2; exit 2; }
    only="$only,$e"
  done
  [ -n "$only" ] || { echo "run_battery.sh: PALLADION_BATTERY_EXECUTORS='$selected' selects no executor" >&2; exit 2; }
fi
# want <executor>: whether this run includes it.
want() { [ -z "$only" ] || [[ "$only," == *",$1,"* ]]; }
for e in lavapipe kosmickrisp; do
  icd="PALLADION_$(tr a-z A-Z <<<"$e")_ICD"
  if [ -n "$only" ] && want "$e" && [ -z "${!icd:-}" ]; then
    echo "run_battery.sh: $e is asked for and $icd is not set" >&2
    exit 2
  fi
done

export PALLADION_REQUIRE_GPU=1 PALLADION_GPU_MUTATIONS=1 PALLADION_GPU_ARTIFACTS="$out"
# Every executor this script runs runs kernels, and says so to the battery: Executor.SaysItRunsKernels fails a run whose
# device states otherwise (the cases that compare bytes only where kernels run would pass there without comparing one).
export PALLADION_GPU_EXECUTOR_RUNS_KERNELS=1
# The watchdog's periodic delivery line (gpu.h, "Nothing blocks without bound"): a minute's count, so a slow run reads
# apart from a hung one in its log.
export PALLADION_GPU_DELIVERY_LINES=1
# The scheduler's readings (battery/sched_test.cpp: a sleeping process's run-queue wait): set here, where the battery
# runs on the gate's hosts, and nowhere by default.
export PALLADION_GPU_SCHED_TESTS=1
# The guard mode (gpu.h, DeviceOptions::guard): the validation layer makes 512 fences for a device, each a file on NVIDIA,
# and it crashes where it cannot. Two devices open at once pass the usual 1,024. A device raises the limit for itself too.
if [ "${PALLADION_GPU_GUARD:-}" = 1 ]; then ulimit -n "$(ulimit -Hn)"; fi
# crash_report <executor> <pid> <status> <stamp>: after a Metal process's non-zero exit, copy the newest crash report
# for that pid written since <stamp> (a file touched before the process started) into the artifacts.
crash_report() {
  local executor="$1" pid="$2" status="$3" stamp="$4"
  [ "$executor" = metal ] && [ "$status" != 0 ] && [ "$(uname -s)" = Darwin ] || return 0
  local dir="${PALLADION_GPU_CRASH_REPORTS:-$HOME/Library/Logs/DiagnosticReports}" name bound=0 found="" f
  name="$(basename "$bin")"
  [ "$status" -gt 128 ] && bound="${PALLADION_GPU_CRASH_REPORT_WAIT_S:-30}"
  local deadline=$((SECONDS + bound)) reports=()
  while :; do
    shopt -s nullglob
    reports=("$dir/$name"-*.ips)
    shopt -u nullglob
    # Newest first, none older than the process; the pid is the report body's "pid" field.
    if [ "${#reports[@]}" -gt 0 ]; then
      while IFS= read -r f; do
        [ "$stamp" -nt "$f" ] && continue
        if grep -qE "\"pid\" *: *$pid[^0-9]" "$f"; then found="$f"; break; fi
      done < <(ls -t "${reports[@]}")
    fi
    [ -n "$found" ] || [ "$SECONDS" -ge "$deadline" ] && break
    sleep 1
  done
  if [ -z "$found" ]; then
    echo "run_battery.sh: no crash report for metal's pid $pid (exit $status) within $bound s"
    return 0
  fi
  local dest="$out/metal/crash-reports"
  mkdir -p "$dest"
  # User paths cut (the report spells them JSON-escaped, \/Users\/<name>), and the machine's report identifiers.
  sed -E -e 's#(\\?/)(Users|home)\\?/[^/\\"[:space:]]+#~#g' \
    -e 's#"(crashReporterKey|sleepWakeUUID|bootSessionUUID)" *: *"[^"]*"#"\1" : "<cut>"#g' "$found" \
    > "$dest/$(basename "$found")"
  echo "run_battery.sh: metal's crash report for pid $pid (exit $status) copied to <out>/metal/crash-reports/$(basename "$found")"
}

rc=0
runs=0
last=0
# run <executor> [VAR=value...] -- [arguments...]: one process, its pid in the lock while it runs; `last` its status.
run() {
  local executor="$1"
  shift
  local vars=()
  while [ "$#" -gt 0 ] && [ "$1" != "--" ]; do vars+=("$1"); shift; done
  [ "$#" -gt 0 ] && shift
  echo "== $executor ${vars[*]:-}"
  runs=$((runs + 1))
  # Every executor here runs kernels: a case skipped as on a device that runs none (testkit::kRunsNoKernels, gtest's
  # report of the run) is a hardware-only case that did not run, and fails the run.
  local report="$out/$executor-run$runs.xml"
  rm -f "$report"
  local stamp="$out/.started-$runs"
  : > "$stamp"
  env PALLADION_GPU_EXECUTOR="$executor" ${vars[@]+"${vars[@]}"} "$bin" "$@" --gtest_output="xml:$report" &
  local pid=$!
  echo "$pid" > "$lock"
  last=0
  local status=0
  # Stopped (run_fuzz_parallel.sh's bound, or a person by this script's pid): the test process goes too, by its pid.
  trap 'kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; rm -f "$lock"; exit 143' TERM INT
  wait "$pid" || { status=$?; rc=1; last=1; }
  trap - TERM INT
  rm -f "$lock"
  crash_report "$executor" "$pid" "$status" "$stamp"
  rm -f "$stamp"
  if [ -f "$report" ] && grep -q "this executor runs no kernels" "$report"; then
    echo "run_battery.sh: $executor runs kernels, and $(grep -c 'this executor runs no kernels' "$report") case(s) skipped" \
      "as on a device that runs none (see $report): a hardware-only case did not run"
    rc=1
    last=1
  fi
}

# The cost run's cases: the timed ones, and the steady loop's, whose driver calls on a frame's path read zero of every
# class without validation (Metal's validation tables included).
cost_cases='BumpCost.*:EncoderCost.*:UploadCost.*:SteadyFrame.*:PipelinedRate.*'
# unvalidated <executor> <validated pass's status> [arguments...]: the cost run, only after the validated pass passed.
unvalidated() {
  local executor="$1" validated="$2"
  shift 2
  if [ "$validated" != 0 ]; then
    echo "== $executor PALLADION_GPU_COST=1 PALLADION_GPU_NO_VALIDATION=1: skipped $cost_cases: the validated pass" \
      "failed on $executor"
    rc=1
    return
  fi
  run "$executor" PALLADION_GPU_COST=1 PALLADION_GPU_NO_VALIDATION=1 -- --gtest_filter="$cost_cases" "$@"
}

if [ "${PALLADION_GPU_HANG_TESTS:-}" = 1 ]; then
  [ "$(uname -s)" = Darwin ] || { echo "run_battery.sh: the GpuHang cases are Metal's (macOS only)" >&2; exit 2; }
  want metal || { echo "run_battery.sh: the GpuHang cases are Metal's, and PALLADION_BATTERY_EXECUTORS='$selected'" \
                       "does not select it" >&2; exit 2; }
  run metal -- --gtest_filter='GpuHang.*' "$@"
  exit "$rc"
fi

if [ "${PALLADION_GPU_FRAME_CHURN:-}" = 1 ]; then
  [ "$(uname -s)" = Darwin ] || { echo "run_battery.sh: the FrameChurn case is Metal's (macOS only)" >&2; exit 2; }
  want metal || { echo "run_battery.sh: the FrameChurn case is Metal's, and PALLADION_BATTERY_EXECUTORS='$selected'" \
                       "does not select it" >&2; exit 2; }
  # Two arms, each run as run does but with the exit the process's own status (a signal's 128 + n), printed: a crash
  # leaves that line, after the case's last flushed one, in the log. The validated arm (the battery's validated
  # switches; Metal takes a fresh command buffer for each list there), with zombies off; then the unvalidated arm (the
  # pooled command buffers), with the validation switches cleared and NSZombieEnabled as the job line sets it, so a
  # message to a released object faults by name. Both always run; the exit is the first non-zero status.
  extra=("$@")  # the script's gtest arguments, for both arms
  churn() {
    local arm="$1"
    shift
    echo "== metal, FrameChurn's $arm arm: $*"
    : > "$out/.started-churn"
    env "$@" PALLADION_GPU_EXECUTOR=metal "$bin" --gtest_filter='FrameChurn.*' ${extra[@]+"${extra[@]}"} &
    local pid=$!
    echo "$pid" > "$lock"
    local status=0
    wait "$pid" || status=$?
    rm -f "$lock"
    echo "run_battery.sh: FrameChurn's $arm arm on metal exited with status $status"
    crash_report metal "$pid" "$status" "$out/.started-churn"
    rm -f "$out/.started-churn"
    [ "$rc" != 0 ] || rc=$status
  }
  churn validated -u NSZombieEnabled MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert
  churn unvalidated -u MTL_DEBUG_LAYER -u MTL_SHADER_VALIDATION -u MTL_DEBUG_LAYER_ERROR_MODE PALLADION_GPU_NO_VALIDATION=1
  exit "$rc"
fi

if [ "${PALLADION_GPU_PIPELINED_RATE:-}" = 1 ]; then
  rate='PipelinedRate.*'
  repeats="${PALLADION_GPU_RATE_REPEATS:-5}"
  # rated <executor> <validation variables...> -- <executor variables...>: the validated pass, then the timed run.
  rated() {
    local executor="$1"
    shift
    local validation=() common=()
    while [ "$#" -gt 0 ] && [ "$1" != "--" ]; do validation+=("$1"); shift; done
    [ "$#" -gt 0 ] && shift
    common=("$@")
    run "$executor" ${common[@]+"${common[@]}"} ${validation[@]+"${validation[@]}"} -- --gtest_filter="$rate"
    if [ "$last" != 0 ]; then
      echo "== $executor PALLADION_GPU_COST=1 PALLADION_GPU_NO_VALIDATION=1: skipped $rate: the validated pass failed on" \
        "$executor"
      rc=1
      return
    fi
    run "$executor" ${common[@]+"${common[@]}"} PALLADION_GPU_COST=1 PALLADION_GPU_NO_VALIDATION=1 -- \
      --gtest_filter="$rate" --gtest_repeat="$repeats"
  }
  if [ "$(uname -s)" = Darwin ]; then
    want metal && rated metal MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert --
    if want kosmickrisp; then
      if [ -n "${PALLADION_KOSMICKRISP_ICD:-}" ]; then
        rated kosmickrisp -- VK_DRIVER_FILES="$PALLADION_KOSMICKRISP_ICD"
      else
        echo "run_battery.sh: PALLADION_KOSMICKRISP_ICD is not set: the pre-flight cannot run" >&2
        rc=1
      fi
    fi
  elif want vulkan; then
    rated vulkan --
  fi
  [ "$runs" -gt 0 ] || { echo "run_battery.sh: no executor ran" >&2; exit 2; }
  exit "$rc"
fi

if [ "$(uname -s)" = Darwin ]; then
  if want metal; then
    # Metal reads its validation switches when the process starts.
    run metal MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert -- "$@"
    validated=$last
    # The pipeline cache is off under shader validation (an archive of instrumented pipelines does not load again),
    # so its case runs again under the debug layer alone (C1 FD2's exception). Not when a GTEST_FILTER picks the cases.
    if [ -z "${GTEST_FILTER:-}" ]; then
      run metal MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert PALLADION_GPU_API_VALIDATION_ONLY=1 \
        -- --gtest_filter='PipelineCache.*:Facts.*' "$@"
      validated=$((validated | last))
    fi
    if [ -z "${GTEST_FILTER:-}" ]; then
      unvalidated metal "$validated" "$@"
    fi
  fi
  # Vulkan on macOS is KosmicKrisp, the pre-flight driver.
  if want kosmickrisp; then
    if [ -n "${PALLADION_KOSMICKRISP_ICD:-}" ]; then
      run kosmickrisp VK_DRIVER_FILES="$PALLADION_KOSMICKRISP_ICD" -- "$@"
    else
      echo "run_battery.sh: PALLADION_KOSMICKRISP_ICD is not set: the pre-flight cannot run" >&2
      rc=1
    fi
  fi
elif want vulkan; then
  run vulkan -- "$@"
  validated=$last
  if [ -z "${GTEST_FILTER:-}" ]; then
    unvalidated vulkan "$validated" "$@"
  fi
fi
# Lavapipe, Mesa's CPU Vulkan driver, when PALLADION_LAVAPIPE_ICD names its ICD manifest (with
# PALLADION_LAVAPIPE_LIBRARY_PATH, when set, for a driver installed under a prefix): the battery under validation, no
# cost run (a CPU driver's times say nothing of a GPU's). A driver that does not open fails every case naming it (the
# executor requires an adapter named llvmpipe). The install's view exports the variable on every Linux machine, and
# the driver exists only where `tools/bootstrap --extra cpu-vulkan` built it (deps.d/n2.lock; the job
# gpu-derivation-cpu). So with no selection a variable naming no file skips lavapipe with one line, and the exit is
# the host's other executors'; a selection naming lavapipe fails by name when the file is not there.
if want lavapipe && [ -n "${PALLADION_LAVAPIPE_ICD:-}" ]; then
  if [ ! -f "$PALLADION_LAVAPIPE_ICD" ] && [ -z "$only" ]; then
    echo "run_battery.sh: skipping lavapipe: PALLADION_LAVAPIPE_ICD names no file ($PALLADION_LAVAPIPE_ICD)" \
         "(not built on this machine: tools/bootstrap --extra cpu-vulkan)" >&2
  elif [ ! -f "$PALLADION_LAVAPIPE_ICD" ]; then
    echo "run_battery.sh: PALLADION_LAVAPIPE_ICD names no file ($PALLADION_LAVAPIPE_ICD): lavapipe cannot run" >&2
    rc=1
  else
    lvp=(VK_DRIVER_FILES="$PALLADION_LAVAPIPE_ICD")
    [ -n "${PALLADION_LAVAPIPE_LIBRARY_PATH:-}" ] &&
      lvp+=(LD_LIBRARY_PATH="$PALLADION_LAVAPIPE_LIBRARY_PATH${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}")
    run lavapipe "${lvp[@]}" -- "$@"
  fi
fi
[ "$runs" -gt 0 ] || { echo "run_battery.sh: no executor ran" >&2; exit 2; }
exit "$rc"
