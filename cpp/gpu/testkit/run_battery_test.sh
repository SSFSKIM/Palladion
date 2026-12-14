#!/usr/bin/env bash
# run_battery.sh's executor selection, with a stand-in binary that prints the executor it was run as (no GPU): a name
# the host cannot run, or a selection that runs nothing, fails by name with a non-zero exit; a runnable one runs
# exactly what it names. A ctest (pld_gpu_run_battery_test), no `gpu` label.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/pld-run-battery-test.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
# The stand-in prints "ran <executor>", with " cost" for a cost run, and a cost run's arguments, and "told <executor>
# runs kernels" when the script says it does; FAKE_FAIL_VALIDATED=1
# fails its validated runs; FAKE_NO_KERNELS=1 reports, in the gtest report it is asked for, a case skipped as on a
# device that runs no kernels.
cat > "$tmp/fake" <<'EOF'
#!/bin/sh
echo "ran $PALLADION_GPU_EXECUTOR${PALLADION_GPU_COST:+ cost}"
[ -n "${PALLADION_GPU_RULE_CANDIDATE:-}" ] && echo "candidate $PALLADION_GPU_RULE_CANDIDATE on $PALLADION_GPU_EXECUTOR"
[ -n "${MTL_DEBUG_LAYER:-}" ] && echo "validated $PALLADION_GPU_EXECUTOR"
[ "${PALLADION_GPU_EXECUTOR_RUNS_KERNELS:-}" = 1 ] && echo "told $PALLADION_GPU_EXECUTOR runs kernels"
[ -n "${PALLADION_GPU_COST:-}" ] && echo "cost arguments $*"
for a in "$@"; do
  case "$a" in --gtest_output=xml:*)
    if [ "${FAKE_NO_KERNELS:-}" = 1 ]; then
      echo '<testcase result="skipped"><skipped message="x.cpp:1&#x0A;this executor runs no kernels&#x0A;"/></testcase>' > "${a#--gtest_output=xml:}"
    else
      echo '<testcase result="completed"/>' > "${a#--gtest_output=xml:}"
    fi ;;
  esac
done
[ "${FAKE_FAIL_VALIDATED:-}" = 1 ] && [ -z "${PALLADION_GPU_NO_VALIDATION:-}" ] && exit 1
exit 0
EOF
chmod +x "$tmp/fake"
: > "$tmp/icd.json"
fail=0
# expect <rc> <output pattern> <env...>: runs the script with the environment given. With ABSENT=<pattern> before the
# call, the output must also not match that pattern.
expect() {
  local want="$1" pattern="$2" absent="${ABSENT:-}"
  shift 2
  local out rc
  out="$(env -u PALLADION_KOSMICKRISP_ICD -u PALLADION_LAVAPIPE_ICD -u PALLADION_LAVAPIPE_LIBRARY_PATH \
    -u PALLADION_BATTERY_EXECUTORS -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_GPU_FRAME_CHURN TMPDIR="$tmp" "$@" \
    bash "$here/run_battery.sh" "$tmp/fake" "$tmp/out" 2>&1)"
  rc=$?
  if [ "$rc" != "$want" ] || ! grep -qE "$pattern" <<<"$out" || { [ -n "$absent" ] && grep -qE "$absent" <<<"$out"; }; then
    echo "FAIL: $* -> rc $rc (want $want), output:" >&2
    sed 's/^/  /' <<<"$out" >&2
    fail=1
  fi
}
# expect_not <output pattern> <env...>: no line of the script's output matches.
expect_not() {
  local pattern="$1"
  shift
  local out
  out="$(env -u PALLADION_KOSMICKRISP_ICD -u PALLADION_LAVAPIPE_ICD -u PALLADION_LAVAPIPE_LIBRARY_PATH \
    -u PALLADION_BATTERY_EXECUTORS -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_GPU_FRAME_CHURN TMPDIR="$tmp" "$@" \
    bash "$here/run_battery.sh" "$tmp/fake" "$tmp/out" 2>&1)"
  if grep -qE "$pattern" <<<"$out"; then
    echo "FAIL: $* -> a line matches '$pattern', output:" >&2
    sed 's/^/  /' <<<"$out" >&2
    fail=1
  fi
}
if [ "$(uname -s)" = Darwin ]; then
  foreign=vulkan
  expect 0 '^ran metal$' PALLADION_BATTERY_EXECUTORS=metal
  expect 0 '^ran kosmickrisp$' PALLADION_BATTERY_EXECUTORS=kosmickrisp PALLADION_KOSMICKRISP_ICD="$tmp/icd.json"
  expect 0 '^ran metal$' PALLADION_GPU_HANG_TESTS=1 PALLADION_BATTERY_EXECUTORS=metal
  # FrameChurn runs alone on metal, and its exit is the process's own.
  ABSENT='^ran kosmickrisp|cost' expect 0 'FrameChurn on metal exited with status 0' PALLADION_GPU_FRAME_CHURN=1 \
    PALLADION_KOSMICKRISP_ICD="$tmp/icd.json"
  expect 1 'FrameChurn on metal exited with status 1' PALLADION_GPU_FRAME_CHURN=1 FAKE_FAIL_VALIDATED=1
  expect 2 'FrameChurn' PALLADION_GPU_FRAME_CHURN=1 PALLADION_BATTERY_EXECUTORS=lavapipe PALLADION_LAVAPIPE_ICD="$tmp/icd.json"
else
  expect 2 'FrameChurn' PALLADION_GPU_FRAME_CHURN=1
  foreign=metal
  expect 0 '^ran vulkan$' PALLADION_BATTERY_EXECUTORS=vulkan
fi
expect 2 "names '$foreign', which this host cannot run" PALLADION_BATTERY_EXECUTORS=$foreign
expect 2 "names 'kosmickrisp'|PALLADION_KOSMICKRISP_ICD" PALLADION_BATTERY_EXECUTORS=kosmickrisp
expect 0 '^ran lavapipe$' PALLADION_BATTERY_EXECUTORS=lavapipe PALLADION_LAVAPIPE_ICD="$tmp/icd.json"
expect 2 'PALLADION_LAVAPIPE_ICD is not set' PALLADION_BATTERY_EXECUTORS=lavapipe
# The GpuHang cases are Metal's: a selection without metal runs none of them, and says so.
expect 2 'GpuHang' PALLADION_GPU_HANG_TESTS=1 PALLADION_BATTERY_EXECUTORS=lavapipe PALLADION_LAVAPIPE_ICD="$tmp/icd.json"
# Every Linux install's view exports PALLADION_LAVAPIPE_ICD, whether or not that machine built the driver (the extra
# cpu-vulkan, deps.d/n2.lock). With no selection, a variable naming no file skips lavapipe with one line naming the
# path, and the exit is the host's other executors'; a selection naming lavapipe still fails by name.
if [ "$(uname -s)" = Darwin ]; then others=(PALLADION_KOSMICKRISP_ICD="$tmp/icd.json"); hw='^ran metal$'; else others=(); hw='^ran vulkan$'; fi
ABSENT='^ran lavapipe$' expect 0 "skipping lavapipe: PALLADION_LAVAPIPE_ICD names no file \($tmp/unbuilt/lvp_icd.json\)" \
  ${others[@]+"${others[@]}"} PALLADION_LAVAPIPE_ICD="$tmp/unbuilt/lvp_icd.json"
ABSENT='^ran lavapipe$' expect 0 "$hw" ${others[@]+"${others[@]}"} PALLADION_LAVAPIPE_ICD="$tmp/unbuilt/lvp_icd.json"
expect 2 "PALLADION_LAVAPIPE_ICD names no file \($tmp/unbuilt/lvp_icd.json\): lavapipe cannot run" \
  PALLADION_BATTERY_EXECUTORS=lavapipe PALLADION_LAVAPIPE_ICD="$tmp/unbuilt/lvp_icd.json"
ABSENT='lavapipe' expect 0 "$hw" ${others[@]+"${others[@]}"}
# With no selection and a driver that is there, lavapipe runs beside the host's other executors.
expect 0 '^ran lavapipe$' ${others[@]+"${others[@]}"} PALLADION_LAVAPIPE_ICD="$tmp/icd.json"
expect 2 "names 'bogus', not an executor" PALLADION_BATTERY_EXECUTORS=bogus
# An executor whose validated pass failed gets no unvalidated cost run: it says so, and the job fails.
gpu=vulkan
[ "$(uname -s)" = Darwin ] && gpu=metal
cases='BumpCost\.\*:EncoderCost\.\*:SteadyFrame\.\*:PipelinedRate\.\*'
expect 0 "^ran $gpu cost$" PALLADION_BATTERY_EXECUTORS=$gpu
expect 0 "^cost arguments --gtest_filter=$cases" PALLADION_BATTERY_EXECUTORS=$gpu
expect 1 "skipped $cases: the validated pass failed on $gpu" PALLADION_BATTERY_EXECUTORS=$gpu FAKE_FAIL_VALIDATED=1
expect_not "^ran $gpu cost$" PALLADION_BATTERY_EXECUTORS=$gpu FAKE_FAIL_VALIDATED=1
# Every executor the script runs runs kernels: a case skipped as on a device that runs none fails the run.
expect 1 "$gpu runs kernels, and 1 case\(s\) skipped as on a device that runs none" PALLADION_BATTERY_EXECUTORS=$gpu \
  FAKE_NO_KERNELS=1
expect_not "skipped as on a device that runs none" PALLADION_BATTERY_EXECUTORS=$gpu
# ... and says so to the battery (Executor.SaysItRunsKernels checks the device's statement against it).
expect 0 "^told $gpu runs kernels$" PALLADION_BATTERY_EXECUTORS=$gpu
# The pipelined rate alone (gpu-pipelined-rate): on the host's GPU executor a validated pass of PipelinedRate.*, then the
# timed run of them without validation, five repetitions, with the environment handed through; none after a failed
# validated pass; no other case runs.
if [ "$(uname -s)" = Darwin ]; then rateHw=(PALLADION_BATTERY_EXECUTORS=metal); else rateHw=(PALLADION_BATTERY_EXECUTORS=vulkan); fi
ABSENT='BumpCost|EncoderCost|SteadyFrame' expect 0 "^ran $gpu cost$" PALLADION_GPU_PIPELINED_RATE=1 "${rateHw[@]}"
expect 0 "^cost arguments --gtest_filter=PipelinedRate\.\* --gtest_repeat=5" PALLADION_GPU_PIPELINED_RATE=1 "${rateHw[@]}"
expect 0 "^candidate today\+compute-src on $gpu$" PALLADION_GPU_PIPELINED_RATE=1 PALLADION_GPU_RULE_CANDIDATE=today+compute-src "${rateHw[@]}"
expect 1 "skipped PipelinedRate\.\*: the validated pass failed on $gpu" PALLADION_GPU_PIPELINED_RATE=1 FAKE_FAIL_VALIDATED=1 "${rateHw[@]}"
expect_not "^ran $gpu cost$" PALLADION_GPU_PIPELINED_RATE=1 FAKE_FAIL_VALIDATED=1 "${rateHw[@]}"
if [ "$(uname -s)" = Darwin ]; then
  expect 0 "^validated metal$" PALLADION_GPU_PIPELINED_RATE=1 PALLADION_BATTERY_EXECUTORS=metal
  expect 0 "^ran kosmickrisp cost$" PALLADION_GPU_PIPELINED_RATE=1 PALLADION_BATTERY_EXECUTORS=kosmickrisp \
    PALLADION_KOSMICKRISP_ICD="$tmp/icd.json"
fi
# SCRATCH: the job's line is interleaved over rule candidates: on the Vulkan executor it names (KosmicKrisp here on the
# mini, the L4's elsewhere), every candidate's validated pass first, then five repetitions of every candidate timed, the
# order rotated by one each repetition; Metal does not run.
if ! rateLine="$(python3 -c 'import sys, tomllib
print(next(j["run"] for j in tomllib.load(open(sys.argv[1], "rb"))["job"] if j["name"] == "gpu-pipelined-rate"))' \
  "$(cd "$here/../../.." && pwd)/ci/jobs.d/n2.toml")"; then
  echo "FAIL: no job gpu-pipelined-rate in ci/jobs.d/n2.toml" >&2
  fail=1
else
  rateLine="${rateLine//cpp\/gpu\/testkit\/run_battery.sh/$here/run_battery.sh}"
  rateLine="${rateLine//build\/release\/cpp\/gpu\/tests\/pld_gpu_battery/$tmp/fake}"
  if [ "$(uname -s)" = Darwin ]; then vk=kosmickrisp; cands="today today+compute-src"; else vk=vulkan; cands="today today+compute-src today+wide-src"; fi
  out="$(env -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_GPU_FRAME_CHURN -u PALLADION_LAVAPIPE_ICD \
    -u PALLADION_BATTERY_EXECUTORS PALLADION_KOSMICKRISP_ICD="$tmp/icd.json" PALLADION_ARTIFACTS="$tmp/out" TMPDIR="$tmp" \
    bash -c "$rateLine" 2>&1)"
  want=""
  for c in $cands; do want+="validated $c;"; done
  read -r -a cl <<<"$cands"
  for r in 1 2 3 4 5; do for ((i = 0; i < ${#cl[@]}; i++)); do want+="timed ${cl[$(((r - 1 + i) % ${#cl[@]}))]} $r;"; done; done
  got="$(sed -nE "s/^== $vk .*PALLADION_GPU_COST=1 PALLADION_GPU_NO_VALIDATION=1 PALLADION_GPU_RULE_CANDIDATE=([^ ]+) PALLADION_GPU_RATE_REPETITION=([0-9]+)\$/timed \1 \2;/p; s/^== $vk .*PALLADION_GPU_RULE_CANDIDATE=([^ ]+)\$/validated \1;/p" <<<"$out" | tr -d '\n')"
  if [ "$?" != 0 ] || [ "$got" != "$want" ] || { [ "$(uname -s)" = Darwin ] && ! grep -q '^== metal: not run' <<<"$out"; }; then
    echo "FAIL: gpu-pipelined-rate's interleaved line; want: $want; got: $got; output:" >&2
    sed 's/^/  /' <<<"$out" >&2
    fail=1
  fi
fi
# The job gpu-driver-cases (ci/jobs.d/n2.toml) sets what its cases need in its own line, since the gate carries no
# environment: its line, run with a stand-in binary that prints what reached it, must hand it the variable and the filter.
root="$(cd "$here/../../.." && pwd)"
printf '#!/bin/sh\necho "cases $PALLADION_GPU_DRIVER_CASES filter $GTEST_FILTER on $PALLADION_GPU_EXECUTOR"\n' > "$tmp/fake-env"
chmod +x "$tmp/fake-env"
if ! line="$(python3 -c 'import sys, tomllib
print(next(j["run"] for j in tomllib.load(open(sys.argv[1], "rb"))["job"] if j["name"] == "gpu-driver-cases"))' \
  "$root/ci/jobs.d/n2.toml")"; then
  echo "FAIL: no job gpu-driver-cases in ci/jobs.d/n2.toml" >&2
  fail=1
else
  if [ "$(uname -s)" = Darwin ]; then hwExec=metal; else hwExec=vulkan; fi
  line="${line//cpp\/gpu\/testkit\/run_battery.sh/$here/run_battery.sh}"
  line="${line//build\/release\/cpp\/gpu\/tests\/pld_gpu_battery/$tmp/fake-env}"
  out="$(env -u PALLADION_GPU_DRIVER_CASES -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_LAVAPIPE_ICD \
    PALLADION_BATTERY_EXECUTORS=$hwExec PALLADION_ARTIFACTS="$tmp/out" TMPDIR="$tmp" bash -c "$line" 2>&1)"
  if [ "$?" != 0 ] || ! grep -qE "^cases 1 filter VkCopyOrder\.\* on $hwExec\$" <<<"$out"; then
    echo "FAIL: gpu-driver-cases' line does not hand the binary PALLADION_GPU_DRIVER_CASES=1 and the filter; output:" >&2
    sed 's/^/  /' <<<"$out" >&2
    fail=1
  fi
fi
# SCRATCH (c12/n2-rule-candidates): each rule candidate's fresh job hands the binary its candidate and the fresh mode.
printf '#!/bin/sh\necho "candidate $PALLADION_GPU_RULE_CANDIDATE fresh $PALLADION_DIFFERENTIAL_FRESH filter $GTEST_FILTER on $PALLADION_GPU_EXECUTOR"\n' > "$tmp/fake-cand"
chmod +x "$tmp/fake-cand"
for jc in wide-src:today+wide-src release:release compute-src:today+compute-src; do
  job="gpu-fuzz-fresh-${jc%%:*}" cand="${jc#*:}"
  if ! line="$(python3 -c 'import sys, tomllib
print(next(j["run"] for j in tomllib.load(open(sys.argv[1], "rb"))["job"] if j["name"] == sys.argv[2]))' \
    "$root/ci/jobs.d/n2.toml" "$job")"; then
    echo "FAIL: no job $job in ci/jobs.d/n2.toml" >&2; fail=1; continue
  fi
  if [ "$(uname -s)" = Darwin ]; then hwExec=metal; else hwExec=vulkan; fi
  line="${line//cpp\/gpu\/testkit\/run_battery.sh/$here/run_battery.sh}"
  line="${line//build\/release\/cpp\/gpu\/tests\/pld_gpu_battery/$tmp/fake-cand}"
  out="$(env -u PALLADION_GPU_RULE_CANDIDATE -u PALLADION_DIFFERENTIAL_FRESH -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS \
    -u PALLADION_LAVAPIPE_ICD PALLADION_BATTERY_EXECUTORS=$hwExec PALLADION_ARTIFACTS="$tmp/out" TMPDIR="$tmp" bash -c "$line" 2>&1)"
  if [ "$?" != 0 ] || ! grep -qF "candidate $cand fresh 1 filter Differential.FreshMemory on $hwExec" <<<"$out" ||
     ! grep -qF "PALLADION_GPU_RULE_CANDIDATE=$cand" <<<"$out"; then
    echo "FAIL: $job's line does not hand the binary PALLADION_GPU_RULE_CANDIDATE=$cand and the fresh mode; output:" >&2
    sed 's/^/  /' <<<"$out" >&2
    fail=1
  fi
done
expect 2 'selects no executor' PALLADION_BATTERY_EXECUTORS=,
exit "$fail"
