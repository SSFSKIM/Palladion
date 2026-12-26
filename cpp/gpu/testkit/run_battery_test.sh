#!/usr/bin/env bash
# run_battery.sh's executor selection, with a stand-in binary that prints the executor it was run as (no GPU): a name
# the host cannot run, or a selection that runs nothing, fails by name with a non-zero exit; a runnable one runs
# exactly what it names. A ctest (pld_gpu_run_battery_test), no `gpu` label.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/pld-run-battery-test.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
# The stand-in prints "ran <executor>", with " cost" for a cost run, and a cost run's arguments, and "told <executor>
# runs kernels" when the script says it does, and which validation and zombie switches reached it; FAKE_FAIL_VALIDATED=1
# fails its validated runs; FAKE_NO_KERNELS=1 reports, in the gtest report it is asked for, a case skipped as on a
# device that runs no kernels.
cat > "$tmp/fake" <<'EOF'
#!/bin/sh
echo "ran $PALLADION_GPU_EXECUTOR${PALLADION_GPU_COST:+ cost}"
[ -n "${PALLADION_GPU_RULE_CANDIDATE:-}" ] && echo "candidate $PALLADION_GPU_RULE_CANDIDATE on $PALLADION_GPU_EXECUTOR"
[ -n "${MTL_DEBUG_LAYER:-}" ] && echo "validated $PALLADION_GPU_EXECUTOR"
[ -n "${PALLADION_GPU_NO_VALIDATION:-}" ] && echo "unvalidated $PALLADION_GPU_EXECUTOR"
[ -n "${PALLADION_GPU_NO_VALIDATION:-}" ] && [ -n "${MTL_DEBUG_LAYER:-}${MTL_SHADER_VALIDATION:-}" ] && echo "unvalidated, validation set"
[ -n "${NSZombieEnabled:-}" ] && echo "zombies on $PALLADION_GPU_EXECUTOR${MTL_DEBUG_LAYER:+ validated}"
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
# FAKE_CRASH=1: a validated Metal run writes a crash report for its own pid, as macOS does, then aborts. Beside it, the
# reports the script must pass over: an older one for the same pid, and a newer one for another pid.
if [ "${FAKE_CRASH:-}" = 1 ] && [ "$PALLADION_GPU_EXECUTOR" = metal ] && [ -n "${MTL_DEBUG_LAYER:-}" ]; then
  r="$PALLADION_GPU_CRASH_REPORTS"
  mkdir -p "$r"
  printf '{"app_name":"fake"}\n{"pid" : %s, "procPath" : "\\/Users\\/someone\\/x\\/fake", "crashReporterKey" : "K-1", "marker" : "OLD"}\n' $$ > "$r/fake-2020-01-01-000000.ips"
  touch -t 202001010000 "$r/fake-2020-01-01-000000.ips"
  printf '{"app_name":"fake"}\n{"pid" : %s, "procPath" : "\\/Users\\/someone\\/x\\/fake", "crashReporterKey" : "K-1", "marker" : "REPORT-BODY"}\n' $$ > "$r/fake-2030-01-01-000000.ips"
  sleep 1
  printf '{"app_name":"fake"}\n{"pid" : 1%s, "marker" : "OTHER"}\n' $$ > "$r/fake-2030-01-01-000001.ips"
  kill -ABRT $$
fi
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
    -u PALLADION_BATTERY_EXECUTORS -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_GPU_FRAME_CHURN TMPDIR="$tmp" \
    PALLADION_GPU_CRASH_REPORTS="$tmp/reports" PALLADION_GPU_CRASH_REPORT_WAIT_S=2 "$@" \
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
    -u PALLADION_BATTERY_EXECUTORS -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_GPU_FRAME_CHURN TMPDIR="$tmp" \
    PALLADION_GPU_CRASH_REPORTS="$tmp/reports" PALLADION_GPU_CRASH_REPORT_WAIT_S=2 "$@" \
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
  # FrameChurn runs alone on metal, a validated arm and an unvalidated one, each exit the process's own; the job's
  # zombies reach the unvalidated arm only, and the validation switches the validated arm only.
  ABSENT='^ran kosmickrisp|cost|zombies on metal validated' expect 0 \
    "FrameChurn's validated arm on metal exited with status 0" PALLADION_GPU_FRAME_CHURN=1 NSZombieEnabled=YES \
    MTL_DEBUG_LAYER=1 PALLADION_KOSMICKRISP_ICD="$tmp/icd.json"
  ABSENT='unvalidated, validation set' expect 0 "FrameChurn's unvalidated arm on metal exited with status 0" \
    PALLADION_GPU_FRAME_CHURN=1 NSZombieEnabled=YES MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1
  expect 0 '^zombies on metal$' PALLADION_GPU_FRAME_CHURN=1 NSZombieEnabled=YES
  expect 0 '^unvalidated metal$' PALLADION_GPU_FRAME_CHURN=1
  # The exit is the first non-zero status; the unvalidated arm runs after a failed validated one.
  expect 1 "FrameChurn's validated arm on metal exited with status 1" PALLADION_GPU_FRAME_CHURN=1 FAKE_FAIL_VALIDATED=1
  expect 1 "FrameChurn's unvalidated arm on metal exited with status 0" PALLADION_GPU_FRAME_CHURN=1 FAKE_FAIL_VALIDATED=1
  expect 2 'FrameChurn' PALLADION_GPU_FRAME_CHURN=1 PALLADION_BATTERY_EXECUTORS=lavapipe PALLADION_LAVAPIPE_ICD="$tmp/icd.json"
  # After a Metal process's non-zero exit, the newest crash report for its pid written since it started is copied,
  # user paths and the machine's report identifiers cut, into <out>/metal/crash-reports/; the log names the copy and
  # never carries the report. FrameChurn's job and gpu-battery's Metal pass alike.
  # crashed <what>: the copy is the crashed process's own report, cut, and alone.
  crashed() {
    local copies=("$tmp/out/metal/crash-reports"/*.ips)
    if [ "${#copies[@]}" != 1 ] || [ "$(basename "${copies[0]}")" != fake-2030-01-01-000000.ips ] ||
       ! grep -q REPORT-BODY "${copies[0]}" || grep -qE 'Users|K-1' "${copies[0]}"; then
      echo "FAIL: $1: the copied crash report is not the process's own, cut:" >&2
      ls "$tmp/out/metal/crash-reports" >&2
      sed 's/^/  /' "${copies[@]}" >&2
      fail=1
    fi
  }
  for job in "PALLADION_GPU_FRAME_CHURN=1" "PALLADION_BATTERY_EXECUTORS=metal"; do
    rm -rf "$tmp/out" "$tmp/reports"
    [ "$job" = PALLADION_GPU_FRAME_CHURN=1 ] && want=134 || want=1
    ABSENT='REPORT-BODY|OTHER|OLD' expect "$want" "metal's crash report for pid [0-9]+ \(exit 134\) copied to <out>/metal/crash-reports/fake-2030-01-01-000000\.ips" \
      "$job" FAKE_CRASH=1
    crashed "$job"
  done
  # A failing exit with no report: one line, no wait, and nothing copied.
  rm -rf "$tmp/out" "$tmp/reports"
  expect 1 "no crash report for metal's pid [0-9]+ \(exit 1\) within 0 s" PALLADION_GPU_FRAME_CHURN=1 FAKE_FAIL_VALIDATED=1
  [ ! -e "$tmp/out/metal/crash-reports" ] || { echo "FAIL: a crash report was copied after a plain failing exit" >&2; fail=1; }
  # A passing run, or another executor's failure, looks for none.
  expect_not 'crash report' PALLADION_GPU_FRAME_CHURN=1
  expect_not 'crash report' PALLADION_BATTERY_EXECUTORS=kosmickrisp PALLADION_KOSMICKRISP_ICD="$tmp/icd.json" FAKE_FAIL_VALIDATED=1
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
cases='BumpCost\.\*:EncoderCost\.\*:UploadCost\.\*:SteadyFrame\.\*:PipelinedRate\.\*'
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
ABSENT='BumpCost|EncoderCost|UploadCost|SteadyFrame' expect 0 "^ran $gpu cost$" PALLADION_GPU_PIPELINED_RATE=1 "${rateHw[@]}"
expect 0 "^cost arguments --gtest_filter=PipelinedRate\.\* --gtest_repeat=5" PALLADION_GPU_PIPELINED_RATE=1 "${rateHw[@]}"
expect 0 "^candidate today\+compute-src on $gpu$" PALLADION_GPU_PIPELINED_RATE=1 PALLADION_GPU_RULE_CANDIDATE=today+compute-src "${rateHw[@]}"
expect 1 "skipped PipelinedRate\.\*: the validated pass failed on $gpu" PALLADION_GPU_PIPELINED_RATE=1 FAKE_FAIL_VALIDATED=1 "${rateHw[@]}"
expect_not "^ran $gpu cost$" PALLADION_GPU_PIPELINED_RATE=1 FAKE_FAIL_VALIDATED=1 "${rateHw[@]}"
if [ "$(uname -s)" = Darwin ]; then
  expect 0 "^validated metal$" PALLADION_GPU_PIPELINED_RATE=1 PALLADION_BATTERY_EXECUTORS=metal
  expect 0 "^ran kosmickrisp cost$" PALLADION_GPU_PIPELINED_RATE=1 PALLADION_BATTERY_EXECUTORS=kosmickrisp \
    PALLADION_KOSMICKRISP_ICD="$tmp/icd.json"
fi
# The job's line hands the binary its mode: run with a stand-in that prints what reached it.
if ! rateLine="$(python3 -c 'import sys, tomllib
print(next(j["run"] for j in tomllib.load(open(sys.argv[1], "rb"))["job"] if j["name"] == "gpu-pipelined-rate"))' \
  "$(cd "$here/../../.." && pwd)/ci/jobs.d/n2.toml")"; then
  echo "FAIL: no job gpu-pipelined-rate in ci/jobs.d/n2.toml" >&2
  fail=1
else
  rateLine="${rateLine//cpp\/gpu\/testkit\/run_battery.sh/$here/run_battery.sh}"
  rateLine="${rateLine//build\/release\/cpp\/gpu\/tests\/pld_gpu_battery/$tmp/fake}"
  out="$(env -u GTEST_FILTER -u PALLADION_GPU_HANG_TESTS -u PALLADION_GPU_FRAME_CHURN -u PALLADION_LAVAPIPE_ICD \
    "${rateHw[@]}" PALLADION_ARTIFACTS="$tmp/out" TMPDIR="$tmp" bash -c "$rateLine" 2>&1)"
  if [ "$?" != 0 ] || ! grep -qE "^cost arguments --gtest_filter=PipelinedRate\.\* --gtest_repeat=5" <<<"$out"; then
    echo "FAIL: gpu-pipelined-rate's line does not run the pipelined rate's timed repetitions; output:" >&2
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
expect 2 'selects no executor' PALLADION_BATTERY_EXECUTORS=,
exit "$fail"
