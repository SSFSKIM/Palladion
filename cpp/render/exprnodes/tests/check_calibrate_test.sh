#!/usr/bin/env bash
# check.sh's calibrate mode, its own wiring (timed(), the GPU-quiet guard's reads, the artifacts and the refit), run in a
# stand-in checkout: the real check.sh and N3's gpu_quiet.sh (cpp/graph/check, sourced) beside stubs of the harness
# binary, the refit, the package build, run_battery.sh, tools/measure and the guard's host (N3's PLD_GPU_QUIET_HOST
# form: its reads of the process table, lsof, ioreg, a process's arguments and mark.sh). Shows:
#   - a BEFORE refusal skips CalibrateStampFree and the refit, and fails the run by name;
#   - an AFTER refusal appends the typed `refused when=after` record to each artifact and writes REFUSED, the refit
#     exits 3, and the run fails by name, the battery's status whatever it was; the battery's log ends with the
#     refusal after a newline, or is quarantined (.refused.log) where it will not take it;
#   - a quiet run runs CalibrateStampFree, then each artifact's guard-clear (after the after-read passed, the battery
#     having passed), then the refit, and exits 0 where the refit reads its rows as fitted with
#     the chain verdict owed (its 6); a refit reading them pending (4) fails the run by name;
#   - a battery that failed, the after-read quiet: the refusal-only clearance alone (a passing verdict stays pending),
#     the refit's 4 a named failure;
#   - the first line says whether the run is a rehearsal (PLD_REHEARSAL=1), which calls the same; the last, once, is
#     the wall time;
#   - both forms: the separate six (calibrate-artifacts/separate) are cleared, marked refused and refit beside the
#     fused six, and the closing line says whether the measurement is valid (the guard clear and the sitting's line);
#     a separate clearance refused is logged, never the job's failure;
#   - a palladiond lingering in the job's own runtime directory (its --socket's) is the job's own, never refused;
#   - a failed validated cover skips everything after it;
#   - the artifacts' run id is the gate's (its env, else runs/<id>/ in the path), else local;
#   - a measure lock not taken (tools/measure's 75) fails the run by name, never a 75 the gate could read as a skip.
set -euo pipefail
src=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/pld-n4-check-test.XXXXXX")
trap 'rm -rf "$t"' EXIT
# N3's guard honours PLD_GPU_QUIET_HOST only inside the run's TMPDIR.
export TMPDIR=$t
fail() { echo "check_calibrate_test: FAIL: $*" >&2; exit 1; }
root=$t/root
mkdir -p "$root/cpp/render/exprnodes" "$root/cpp/graph/check" "$root/build/release/bin" "$root/build/release/cpp/ir" "$root/cpp/gpu/testkit" \
  "$root/examples/expr_surface" "$root/tools" "$t/stubs"
cp "$src/check.sh" "$root/cpp/render/exprnodes/"
cp "$src/../../graph/check/gpu_quiet.sh" "$root/cpp/graph/check/"
echo "expr_surface examples/expr_surface/scene.py --size 64x36" > "$root/examples/SUPPORTED"
# Every stub notes its call in $T/calls.
stub() { printf '#!/usr/bin/env bash\n%s\n' "$2" > "$1"; chmod +x "$1"; }
stub "$root/build/release/bin/pld-exprnodes-check" '
if [[ ${1-} == --gtest_list_tests ]]; then
  printf "Check.\n"; for c in IdentityWithTodaysPrepass AForcedCutGivesTheSameBytes AStraddlingCutGivesTheSameBytes \
    AFoldedAxisGivesTheSameBytesAndItsPaddingWritesNothing TwoOrdersAndReuseAcrossFrames \
    EachNegativeControlFailsItsOwnRegionOnly WarmCostPerStructure SweepFitsAnUpperEnvelope CalibrateStampFree; do echo "  $c"; done
fi'
stub "$root/build/release/bin/palladiond" ':'
stub "$root/build/release/bin/graph-calibrate-refit" '
a=${!#}
if [[ $2 == --refusal-only ]]; then
  echo "guard-clear --refusal-only $(basename "$a")" >> "$T/calls"; echo "guard-clear-refusal-only" >> "$a"
else
  echo "guard-clear $(basename "$a")" >> "$T/calls"
  [[ -e $T/separate_clear_fails && $a == */separate/* ]] && { echo "guard-clear: refused" >&2; exit 1; }
  [[ $1 == --guard-clear ]] && echo "guard-clear" >> "$a"
fi'
stub "$root/build/release/cpp/ir/pld-ir" ':'
stub "$root/build/release/bin/pld-exprnodes-refit" '
echo "refit $*" >> "$T/calls"
[[ -e $1/REFUSED ]] && { echo "pld-exprnodes-refit: $1: the sitting is refused" >&2; exit 3; }
[[ -e $T/refit_pending ]] && exit 4
for a in "$1"/calibrate-expr-*.txt; do grep -qx guard-clear "$a" || exit 4; done
exit 6'
cat > "$root/examples/expr_surface/scene.py" <<'PY'
import os, sys
out = sys.argv[sys.argv.index("--out") + 1]
os.makedirs(out, exist_ok=True)
open(os.path.join(out, "scene.pldn"), "w").close()
PY
stub "$root/tools/measure" '
echo "measure" >> "$T/calls"
[[ -e $T/lock_busy ]] && { echo "lockf: busy" >&2; exit 75; }
exec "$@"'
# run_battery.sh: each case of GTEST_FILTER passes, but the cover where $T/cover_fails; CalibrateStampFree writes an
# artifact, and starts a foreign palladiond (a render begun mid-run) where $T/render_mid_run, or one in the job's own
# runtime directory where $T/own_lingers.
stub "$root/cpp/gpu/testkit/run_battery.sh" '
echo "battery ${GTEST_FILTER}${PLD_EXPRNODES_RUN_ID:+ run_id=$PLD_EXPRNODES_RUN_ID}" >> "$T/calls"
echo "== $PALLADION_BATTERY_EXECUTORS"
for c in ${GTEST_FILTER//:/ }; do
  if [[ $c == Check.IdentityWithTodaysPrepass && -e $T/cover_fails ]]; then echo "[  FAILED  ] $c (1 ms)"; continue; fi
  if [[ $c == Check.CalibrateStampFree ]]; then
    : > "$PLD_EXPRNODES_ARTIFACT_DIR/calibrate-expr-tape.evaluate.txt"
    mkdir -p "$PLD_EXPRNODES_ARTIFACT_DIR/separate"
    : > "$PLD_EXPRNODES_ARTIFACT_DIR/separate/calibrate-expr-tape.evaluate.txt"
    echo "calibrate-expr measurement valid=yes preflight=pass commits=on-plan submissions=6784"
    [[ -e $T/render_mid_run ]] && echo "900 1 /elsewhere/build/release/bin/palladiond" >> "$T/procs"
    [[ -e $T/own_lingers ]] && echo "901 1 /x/build/release/bin/palladiond" >> "$T/procs"
    [[ -e $T/log_readonly ]] && chmod a-w "$(cat "$T/log_readonly")"
    [[ -e $T/calibrate_fails ]] && { echo "[  FAILED  ] $c (1 ms)"; continue; }
  fi
  echo "[       OK ] $c (1 ms)"
done
echo "[==========] 1 tests ran. (1 ms total)"'
# The guard's host (gpu_quiet.sh's gpu_quiet_host subcommands): the caller's own line, then $T/procs; 901's --socket in
# the job's runtime directory (the guard is given it as PALLADION_RUNTIME_DIR), 900's elsewhere.
stub "$t/stubs/host" '
case $1 in
  os) echo Darwin ;;
  procs) echo "$2 1 /bin/bash"; cat "$T/procs" ;;
  exes) printf "p%s\nftxt\nn/bin/bash\n" "$2" ;;
  args) case $2 in 901) printf "%s\n" /x/build/release/bin/palladiond --socket "$PALLADION_RUNTIME_DIR/palladiond-x.sock" ;;
          900) printf "%s\n" /elsewhere/build/release/bin/palladiond --socket /tmp/palladion-0/palladiond-y.sock ;; esac ;;
  media-cpu) echo 0.0 ;;
  ioreg-util) echo "  | \"PerformanceStatistics\" = {\"Device Utilization %\"=$(cat "$T/util")}" ;;
  ioreg-clients) echo "    | \"IOUserClientCreator\" = \"pid 100, WindowServer\"" ;;
  mark) echo "mark stub" ;;
  nvidia-device) exit 1 ;;
esac'
unset PALLADION_GATE_RUN_ID
export T=$t PLD_GPU_QUIET_HOST=$t/stubs/host PLD_GPU_QUIET_SAMPLE_GAP=0 PALLADION_GATE_HOST=mac

# check <name> <expect rc>: one run of check.sh calibrate in the stand-in checkout.
check() {
  local name=$1 want=$2 rc=0
  rm -f "$t/calls"
  printf '1 0 /sbin/launchd\n100 1 /System/WindowServer\n' > "$t/procs"
  out=$(cd "$root" && bash cpp/render/exprnodes/check.sh "${dir:-$t/out-$name}" calibrate 2>&1) || rc=$?
  [[ $rc == "$want" ]] || fail "$name: exit $rc, wanted $want: $out"
  calls=$(cat "$t/calls" 2> /dev/null || true)
  cp "$t/calls" "$t/calls.$name" 2> /dev/null || true
  [[ -n ${CHECK_TEST_SHOW-} ]] && printf "== %s\n%s\n-- calls\n%s\n" "$name" "$out" "$calls"; true
}
reset() { rm -f "$t/cover_fails" "$t/render_mid_run" "$t/own_lingers" "$t/lock_busy" "$t/log_readonly" "$t/refit_pending" "$t/calibrate_fails" "$t/separate_clear_fails"; echo 1 > "$t/util"; }

# Quiet: the cover, then CalibrateStampFree, then the refit; exit 0.
reset
check quiet 0
[[ $calls == *"battery Check.IdentityWithTodaysPrepass"*"battery Check.CalibrateStampFree"*"guard-clear calibrate-expr-tape.evaluate.txt"*"refit "* ]] ||
  fail "quiet: order: $calls"
[[ $calls == measure* ]] || fail "quiet: not under the measure lock: $calls"
# Both forms: the separate six beside the fused six are cleared too, then the fused refit, then the separate one; and
# the closing line says the measurement is valid (the guard clear, the sitting's own line valid).
[[ $calls == *"guard-clear calibrate-expr-tape.evaluate.txt"*"guard-clear calibrate-expr-tape.evaluate.txt"*"refit "*"/calibrate-artifacts"$'\n'"refit "*"/calibrate-artifacts/separate"* ]] ||
  fail "quiet: both forms' clearance and refits: $calls"
grep -qx guard-clear "$t/out-quiet/calibrate-artifacts/separate/calibrate-expr-tape.evaluate.txt" || fail "quiet: the separate artifact not cleared"
[[ $out == *"n4-expr: measurement valid=yes guard=clear sitting: calibrate-expr measurement valid=yes preflight=pass"* ]] ||
  fail "quiet: the measurement line: $out"
[[ $(head -1 <<< "$out") == "n4-expr: rehearsal=0 mode=calibrate head="* ]] || fail "quiet: the first line: $(head -1 <<< "$out")"
[[ $(grep -c '^n4-expr: wall_s=' <<< "$out") == 1 && $(tail -1 <<< "$out") == "n4-expr: wall_s="* ]] ||
  fail "quiet: one wall-time line, last: $out"
# A rehearsal says so on its first line, and runs the same.
reset
PLD_REHEARSAL=1 check rehearsal 0
[[ $(head -1 <<< "$out") == "n4-expr: rehearsal=1 mode=calibrate "* ]] || fail "rehearsal: the first line: $(head -1 <<< "$out")"
[[ ${calls//out-rehearsal/out-quiet} == "$(cat "$t/calls.quiet")" ]] || fail "rehearsal: other calls than a run's: $calls"
grep -q "^gpu-quiet before: quiet" "$t/out-quiet/n4-expr-gpu-quiet.log" || fail "quiet: no before read logged"
grep -q "^gpu-quiet after: quiet" "$t/out-quiet/n4-expr-gpu-quiet.log" || fail "quiet: no after read logged"
[[ ! -e $t/out-quiet/calibrate-artifacts/REFUSED ]] || fail "quiet: REFUSED written"
! grep -q '^refused ' "$t/out-quiet/calibrate-artifacts/calibrate-expr-tape.evaluate.txt" || fail "quiet: a refused record"
grep -q "^gpu-quiet before: mediaanalysisd cpu 0.0 %" "$t/out-quiet/n4-expr-gpu-quiet.log" || fail "quiet: mediaanalysisd not logged"
[[ $out == *"n4-expr: the sitting's rows are fitted, chain verdict owed"* ]] || fail "quiet: the rows' state: $out"

# A separate artifact refusing its clearance, the fused six passing (their refit's 6): logged, the job passes.
reset
: > "$t/separate_clear_fails"
check separate-clear 0
[[ $out == *"n4-expr: metal calibrate: separate calibrate-expr-tape.evaluate.txt did not take its guard-clear record (exit 1): logged, not the job's"* ]] ||
  fail "separate-clear: the failure not logged: $out"
[[ $out == *"n4-expr: the sitting's rows are fitted, chain verdict owed"* ]] || fail "separate-clear: the fused rows: $out"
grep -qx guard-clear "$t/out-separate-clear/calibrate-artifacts/calibrate-expr-tape.evaluate.txt" ||
  fail "separate-clear: the fused artifact not cleared"

# The refit reads the rows pending (its 4): the run fails by name.
reset
: > "$t/refit_pending"
check pending 1
[[ $out == *"the sitting's artifacts do not refit to a fitted row (exit 4"* ]] || fail "pending: $out"

# The job's own palladiond lingering in its runtime directory: the job's own, quiet.
reset
: > "$t/own_lingers"
check own 0
grep -q "^gpu-quiet after: palladiond pid 901 the job's own" "$t/out-own/n4-expr-gpu-quiet.log" ||
  fail "own: $(grep palladiond "$t/out-own/n4-expr-gpu-quiet.log")"

# BEFORE refused (the GPU busy): CalibrateStampFree and the refit skipped, the run failed by name.
reset
echo 40 > "$t/util"
check before 1
[[ $calls == *"battery Check.IdentityWithTodaysPrepass"* ]] || fail "before: the cover did not run: $calls"
[[ $calls != *"CalibrateStampFree"* && $calls != *"refit"* ]] || fail "before: measured or refitted anyway: $calls"
[[ $out == *"refused: gpu-quiet before: R3: Device Utilization % 40, above 5"* ]] || fail "before: the guard's line: $out"
[[ $out == *"n4-expr: metal calibrate: refused: gpu-quiet before (exit 75"* ]] || fail "before: the run's line: $out"

# AFTER refused (a render started mid-run): REFUSED written, the refit exits 3, the run failed by name.
reset
: > "$t/render_mid_run"
check after 1
[[ $calls == *"CalibrateStampFree"*"refit "* ]] || fail "after: $calls"
[[ $calls != *"guard-clear"* ]] || fail "after: a guard-clear written after a refusal: $calls"
grep -q "^refused: gpu-quiet after: R1: palladiond pid 900 (/elsewhere/build/release/bin/palladiond" \
  "$t/out-after/calibrate-artifacts/REFUSED" || fail "after: REFUSED: $(cat "$t/out-after/calibrate-artifacts/REFUSED" 2>&1)"
[[ $out == *"refused: gpu-quiet after (exit 1"*"its artifacts marked REFUSED"* ]] || fail "after: the run's line: $out"
[[ $(tail -1 "$t/out-after/calibrate-artifacts/calibrate-expr-tape.evaluate.txt") == "refused when=after rule=R1 found=palladiond%20pid%20900"* ]] ||
  fail "after: the artifact's typed record: $(tail -2 "$t/out-after/calibrate-artifacts/calibrate-expr-tape.evaluate.txt")"
[[ $out == *"the sitting's artifacts do not refit to a fitted row (exit 3"* ]] || fail "after: the refit's exit: $out"
[[ $(tail -1 "$t/out-after/calibrate-artifacts/separate/calibrate-expr-tape.evaluate.txt") == "refused when=after rule=R1 "* ]] ||
  fail "after: the separate artifact's typed record"
[[ -e $t/out-after/calibrate-artifacts/separate/REFUSED ]] || fail "after: no REFUSED beside the separate six"
[[ $out == *"n4-expr: measurement valid=no guard=refused-after "* ]] || fail "after: the measurement line: $out"

# A battery that failed after the seal (the occupancy pair, say) and an AFTER refusal: the guard still reads after it,
# and the artifacts take the typed record.
reset
: > "$t/render_mid_run"
: > "$t/calibrate_fails"
check failed-after 1
grep -q "^gpu-quiet after:" "$t/out-failed-after/n4-expr-gpu-quiet.log" || fail "failed-after: no after read"
[[ $(tail -1 "$t/out-failed-after/calibrate-artifacts/calibrate-expr-tape.evaluate.txt") == "refused when=after rule=R1 "* ]] ||
  fail "failed-after: the artifact's typed record"

# A battery that failed after the seal with the after-read quiet: only the refusal-only clearance (a passing verdict
# stays pending), and the refit's 4 fails the run by name.
reset
: > "$t/calibrate_fails"
check failed-quiet 1
[[ $calls == *"battery Check.CalibrateStampFree"*"refit "* ]] || fail "failed-quiet: order: $calls"
[[ $calls == *"battery Check.CalibrateStampFree"*"guard-clear --refusal-only calibrate-expr-tape.evaluate.txt"*"refit "* ]] ||
  fail "failed-quiet: no refusal-only clearance: $calls"
[[ $calls != *"guard-clear calibrate-expr"* ]] || fail "failed-quiet: a full guard-clear after a failed battery: $calls"
[[ $out == *"the battery failed: refusal-only clearance; a passing verdict stays pending"* ]] || fail "failed-quiet: the run's line: $out"
[[ $out == *"the sitting's artifacts do not refit to a fitted row (exit 4"* ]] || fail "failed-quiet: the refit's exit: $out"

# The battery's log (the measurement) ends with the refusal, after a newline.
log=$t/out-after/n4-expr-metal-calibrate.log
[[ $(tail -2 "$log" | head -1) == "" && $(tail -1 "$log") == "refused: gpu-quiet after: R1: palladiond pid 900 (/elsewhere/"* ]] ||
  fail "after: the log's end: $(tail -3 "$log")"
# One that will not take the refusal is quarantined (renamed .refused.log).
reset
: > "$t/render_mid_run"
echo "$t/out-quarantine/n4-expr-metal-calibrate.log" > "$t/log_readonly"
check quarantine 1
[[ ! -e $t/out-quarantine/n4-expr-metal-calibrate.log && -e $t/out-quarantine/n4-expr-metal-calibrate.refused.log ]] ||
  fail "quarantine: $(ls "$t/out-quarantine")"
[[ $out == *"n4-expr-metal-calibrate.log could not be marked refused; quarantined as n4-expr-metal-calibrate.refused.log"* ]] ||
  fail "quarantine: the run's line: $out"
chmod u+w "$t/out-quarantine/n4-expr-metal-calibrate.refused.log"

# The run id the artifacts record: "local" outside the gate; the gate's from its artifact path (runs/<id>/...), never
# the directory's own name ("artifacts" for every gate run); $PALLADION_GATE_RUN_ID before the path.
[[ $(grep CalibrateStampFree "$t/calls.quiet") == *" run_id=local" ]] || fail "run id outside the gate: $(cat "$t/calls.quiet")"
reset
dir=$t/runs/20261216-125436-c12-n4-2d-mini-d239209-35696/mac/n4-expr-calibrate/artifacts check gate 0
[[ $calls == *"battery Check.CalibrateStampFree run_id=20261216-125436-c12-n4-2d-mini-d239209-35696"* ]] || fail "gate run id: $calls"
reset
PALLADION_GATE_RUN_ID=the-gates-own dir=$t/runs/other/mac/n4-expr-calibrate/artifacts check gate-env 0
[[ $calls == *"battery Check.CalibrateStampFree run_id=the-gates-own"* ]] || fail "gate run id from the env: $calls"

# A failed validated cover: nothing after it.
reset
: > "$t/cover_fails"
check cover 1
[[ $calls != *"CalibrateStampFree"* && $calls != *"refit"* ]] || fail "cover: ran on after it: $calls"
[[ ! -e $t/out-cover/n4-expr-gpu-quiet.log ]] || fail "cover: the guard read after a failed cover"
[[ $out == *"the validated covering battery failed"* ]] || fail "cover: the run's line: $out"

# The measure lock not taken: refused by name, exit 1 (not 75), nothing run.
reset
: > "$t/lock_busy"
check lock 1
[[ $out == *"n4-expr: refused: the measure lock was not taken"* ]] || fail "lock: $out"
[[ $calls != *battery* ]] || fail "lock: ran unlocked: $calls"
[[ -n ${CHECK_TEST_SHOW-} ]] && echo "$out"
echo "check_calibrate_test: all cases passed"
