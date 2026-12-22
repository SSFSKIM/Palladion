#!/usr/bin/env bash
# check.sh against stubs, never a device: the corpus driver, the binaries and run_battery.sh are faked. A run passes only
# when every case it names passes once on every executor; inherited overrides are cleared; mac and l4 require every
# scene; linux skips a narrated scene by name and reason and needs the lavapipe manifest.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/cpp/render/overlay2d/tests" "$tmp/cpp/gpu/testkit" "$tmp/examples" "$tmp/build/release/bin" \
  "$tmp/build/release/cpp/ir"
cp "$here/check.sh" "$tmp/cpp/render/overlay2d/check.sh"
cp "$here/runtime_dir.sh" "$tmp/cpp/render/overlay2d/runtime_dir.sh"
mkdir -p "$tmp/tools/lib"
cp "$here/../../../tools/lib/gate.py" "$tmp/tools/lib/gate.py"  # the artifact guard reads the gate's cap from it
printf 'vertex_form\ncircle_area  # narrated\n' > "$tmp/examples/SUPPORTED"
for exe in pld-overlay2d-strips palladiond; do printf '#!/bin/sh\nexit 0\n' > "$tmp/build/release/bin/$exe"; done
printf '#!/bin/sh\nexit 0\n' > "$tmp/build/release/cpp/ir/pld-ir"
cat > "$tmp/build/release/bin/pld-overlay2d-check" <<'STUB'
#!/usr/bin/env bash
[[ $1 == --gtest_list_tests ]] || exit 2
printf 'Overlay2dCheck.\n  NodeLevelIdentityWithTodaysResolve\n  AForcedCutToTheFinestChunkGivesEqualBytes\n  ACutStraddlingTheListBoundaryGivesEqualBytes\n'
printf '  AFusedGridPastOneRowGivesEqualBytes\n  TheBoundaryCutGivesEqualBytes\n  EveryWideTileWidthGivesEqualBytes\n'
[[ $MODE == missingcase ]] || printf '  AnOverlayThatDrawsNothingWritesZeros\n'
printf '  TwoPoisonPatternsGiveEqualProducts\n  EachNegativeControlFailsItsOwnComparisonOnly\n'
STUB
cat > "$tmp/build/release/bin/pld-overlay2d-frames" <<'STUB'
#!/usr/bin/env bash
[[ $1 == --gtest_list_tests ]] || exit 2
printf 'Overlay2dFrames.\n  TheControlEqualsTodaysFrameAndTheProductionChainIsClassified\n'
printf '  TheControlComparisonSeesOneCodeMovedInItsReadback\n  AHeldOverlayGivesTheSameFrameReadFromTheStorePublishedOrKept\n'
STUB
cat > "$tmp/build/release/bin/pld-overlay2d-sweep" <<'STUB'
#!/usr/bin/env bash
[[ $1 == --gtest_list_tests ]] || exit 2
printf 'Overlay2dSweep.\n  CrossingMergesFromItsThirdLayer\n  Validated\n  Timed\nOverlay2dJudge.\n  Validated\n  Timed\n'
STUB
cat > "$tmp/cpp/render/overlay2d/tests/strips_corpus.py" <<'STUB'
import os, sys
out = sys.argv[sys.argv.index("--out") + 1]
require = "--require-all" in sys.argv
skip = os.environ["MODE"] == "skip"
if ("--packages-only" in sys.argv) != (os.environ.get("PLD_N4_2D_PACKAGES_ONLY") == "1"):
    sys.exit("the packages-only option and the run's asking for it differ")
if os.environ.get("RT_LOG"):
    rt = os.environ.get("PALLADION_RUNTIME_DIR", "")
    mode = oct(os.stat(rt).st_mode & 0o777) if rt and os.path.isdir(rt) else "-"
    open(os.environ["RT_LOG"], "a").write("%s %s\n" % (rt, mode))
for name in ("vertex_form", "circle_area"):
    if skip and name == "circle_area":
        print('{"scene": "circle_area", "skipped": "its speech is not in the local blob store"}')
        continue
    os.makedirs(os.path.join(out, name), exist_ok=True)
    open(os.path.join(out, name, "scene.pldn"), "w").close()
    print('{"package": "%s/%s/scene.pldn", "ok": true}' % (out, name))
sys.exit(1 if (skip and require) else 0)
STUB
cat > "$tmp/cpp/gpu/testkit/run_battery.sh" <<'STUB'
#!/usr/bin/env bash
set -eu
[[ -z ${GTEST_REPEAT-}${GTEST_SHUFFLE-}${PALLADION_GPU_PIPELINED_RATE-}${PALLADION_GPU_FRAME_CHURN-}${VK_DRIVER_FILES-} ]]
[[ -z ${PLD_OVERLAY2D_FAIL_REFERENCE+set} ]]
[[ $PLD_OVERLAY2D_STEPS == 1,8 && ( -n $PLD_OVERLAY2D_SCENES || -n ${PLD_OVERLAY2D_PDL-} || $1 == *sweep* ) ]]
case $PLD_OVERLAY2D_FRAMES in
  cover) [[ -z ${PALLADION_GPU_NO_VALIDATION-} ]] ;;
  all) [[ ${PALLADION_GPU_NO_VALIDATION-} == 1 ]] ;;
  *) exit 9 ;;
esac
e=$PALLADION_BATTERY_EXECUTORS
if [[ $e == lavapipe ]]; then [[ ${PLD_OVERLAY2D_REFERENCE-} == determinism ]]; else [[ -z ${PLD_OVERLAY2D_REFERENCE+set} ]]; fi
echo "$e $PLD_OVERLAY2D_FRAMES skipped=${PLD_OVERLAY2D_SKIPPED-}${PLD_OVERLAY2D_PDL:+ pdl${PLD_OVERLAY2D_PDL_SCALES-}}" >> "$CALLS"
[[ $PLD_OVERLAY2D_FRAMES != all ]] || { : > "$PHASE"; rm -f "$PHASE.n"; }  # the quiet stubs answer the read after from here on
echo "== $e"
# STUB_SIG=<n>: a covering run prints n per-frame shape-signature lines, as the real harness does
if [[ $PLD_OVERLAY2D_FRAMES == cover ]]; then
  for ((k = 0; k < ${STUB_SIG:-0}; k++)); do echo "{\"signature\": \"stub $k\", \"frames\": 1}"; done
fi
# STUB_DIAG="<bytes>...": the timed run leaves a diagnostic file of each size under its battery directory
if [[ $PLD_OVERLAY2D_FRAMES == all && -n ${STUB_DIAG-} ]]; then
  mkdir -p "$2"
  for b in $STUB_DIAG; do head -c "$b" /dev/zero > "$2/diag-$b.bin"; done
fi
if [[ $PLD_OVERLAY2D_FRAMES == all && -n ${STUB_SITTING-} && -n ${PLD_OVERLAY2D_SWEEP_ARTIFACT-} ]]; then
  # The boundary cut's sitting: an artifact a row, -simple and -complex before the base path's extension.
  for row in simple complex; do
    a=${PLD_OVERLAY2D_SWEEP_ARTIFACT%.txt}-$row.txt
    # STUB_SEALED_PAD=<bytes>: the simple row's artifact carries a note line of about that many bytes
    { echo 'palladion-calibration-artifact 1'
      [[ $row != simple || -z ${STUB_SEALED_PAD-} ]] || echo "# note pad $(head -c "$STUB_SEALED_PAD" /dev/zero | tr '\0' x)"
      echo 'end points=0'; } > "$a"
    # STUB_SITTING=readonly: an artifact the guard's refused line cannot append to (a full disk's stand-in)
    [[ $STUB_SITTING != readonly ]] || chmod 444 "$a"
    # STUB_SITTING=refused: a sealed artifact whose sweep verdict refused, and the battery fails on it (as the sweep
    # does); refused0: the same verdict under a battery that passed
    [[ $STUB_SITTING != refused* ]] || echo 'verdict failure=not%20measured' >> "$a"
  done
  echo '{"calibrate": "fit"}'
  echo '{"calibrate": "timed-summary"}'
  [[ $STUB_SITTING != refused ]] || { echo "[  FAILED  ] Overlay2dSweep.Timed (1 ms)"; exit 1; }
  # STUB_SITTING=fail: the timed battery fails after the artifact is sealed (a comparison arm's failure)
  [[ $STUB_SITTING != fail ]] || { echo "[  FAILED  ] Overlay2dSweep.Timed (1 ms)"; exit 1; }
fi
n=0
for t in ${GTEST_FILTER//:/ }; do
  [[ $MODE == dropcase && $e == metal && $t == *DrawsNothing* ]] && continue
  [[ $MODE == failcover && $PLD_OVERLAY2D_FRAMES == cover ]] && continue
  echo "[       OK ] $t (1 ms)"
  n=$((n + 1))
done
echo "[==========] $n tests from 1 test suite ran. (5 ms total)"
STUB
# gpu-quiet's reads (N3's cpp/graph/check/gpu_quiet.sh, sourced by check.sh) through its host stand-in
# (PLD_GPU_QUIET_HOST, honoured inside the run's TMPDIR), answering the read BEFORE or, once the timed battery ran, the
# read AFTER: the process table from QPS_BEFORE / QPS_AFTER ("pid ppid name" lines, with check.sh and its ancestors
# unless QPS_NOSELF), the executables lsof would give from QLSOF_BEFORE / QLSOF_AFTER ("pid executable" lines; launchd's
# always; QLSOF_FAIL=<exit>: a scan that gave no records and exited so), the device utilization from QUTIL_BEFORE /
# QUTIL_AFTER (0 by default; samples read in turn, "a+b" two accelerators'), the GPU clients from QCLI_BEFORE /
# QCLI_AFTER, and the --socket under the job's runtime directory for the daemon QOWN_PID alone. tools/measure runs its
# command (and says so); the refit exits as the standing: 3 for a refused line or verdict, 6 cleared, else 4.
mkdir -p "$tmp/qbin" "$tmp/tools" "$tmp/cpp/graph/check"
cp "$here/../../graph/check/gpu_quiet.sh" "$tmp/cpp/graph/check/gpu_quiet.sh"
cat > "$tmp/qhost" <<'STUB'
#!/usr/bin/env bash
after() { [[ -f $PHASE ]]; }
case $1 in
  os) echo Darwin ;;
  procs)
    if after; then v=${QPS_AFTER-}; else v=${QPS_BEFORE-}; fi
    [[ -z $v ]] || printf '%b\n' "$v"
    if [[ -z ${QPS_NOSELF-} ]]; then  # the caller and its ancestors, as a real table holds them
      p=$2
      while [[ -n $p && $p != 0 ]]; do
        pp=$(/bin/ps -o ppid= -p "$p" | tr -d ' ')
        echo "$p ${pp:-0} bash"
        [[ $p != 1 ]] || break
        p=$pp
      done
    fi ;;
  exes)
    [[ -z ${QLSOF_FAIL-} ]] || exit "$QLSOF_FAIL"
    if after; then v=${QLSOF_AFTER-}; else v=${QLSOF_BEFORE-}; fi
    printf 'p1\nn/sbin/launchd\n'
    [[ -z $v ]] || printf '%b\n' "$v" | while read -r pid exe; do printf 'p%s\nn%s\nn/usr/lib/dyld\n' "$pid" "$exe"; done ;;
  args) [[ -z ${QOWN_PID-} || $2 != "$QOWN_PID" ]] || printf 'palladiond\n--socket\n%s/palladiond-0.sock\n' "$PALLADION_RUNTIME_DIR" ;;
  media-cpu) echo 0.0 ;;
  ioreg-util)
    if after; then u=${QUTIL_AFTER-0}; else u=${QUTIL_BEFORE-0}; fi
    n=$(cat "$PHASE.n" 2>/dev/null || echo 0); echo $((n + 1)) > "$PHASE.n"
    read -ra us <<<"$u"; ((${#us[@]})) || exit 0
    u=${us[n < ${#us[@]} ? n : ${#us[@]} - 1]}
    for x in ${u//+/ }; do printf '+-o AGXAccelerator\n    {\n      "PerformanceStatistics" = {"Device Utilization %%"=%s}\n' "$x"; done ;;
  ioreg-clients)
    if after; then c=${QCLI_AFTER-pid 1, WindowServer}; else c=${QCLI_BEFORE-pid 1, WindowServer}; fi
    printf '%b\n' "$c" | while read -r l; do printf '  | "IOUserClientCreator" = "%s"\n' "$l"; done ;;
  mark) echo "mark stub" ;;
  nvidia-device) exit 1 ;;
esac
STUB
chmod +x "$tmp/qhost"
# The sweep and the judge run on macOS: the rest of check.sh's reads take the macOS branch too.
printf '#!/bin/sh\necho Darwin\n' > "$tmp/qbin/uname"
cat > "$tmp/tools/measure" <<'STUB'
#!/usr/bin/env bash
echo "measure: $PALLADION_MEASURE_WAIT"
exec "$@"
STUB
# gpu-quiet's build trees: this checkout's names the Palladion project; another project's does not count.
printf 'CMAKE_BUILD_TYPE:STRING=Release\nCMAKE_PROJECT_NAME:STATIC=Palladion\n' > "$tmp/build/release/CMakeCache.txt"
mkdir -p "$tmp/other/build/release/bin"
printf 'CMAKE_PROJECT_NAME:STATIC=Other\n' > "$tmp/other/build/release/CMakeCache.txt"
# graph-calibrate-refit's stand-in, as N3's: --guard-clear logs "plain <artifact>" (GC_LOG) and fails on a refused
# one; --guard-clear --refusal-only logs "refusal-only <artifact>" only where the verdict refused (a "verdict failure="
# line), else exits 2; --status reads 3 for a refused line or a cleared refused verdict, 6 for a cleared passing one,
# else 4 (an uncleared verdict of either kind is pending). pld-overlay2d-refit exits as the standing.
cat > "$tmp/build/release/bin/graph-calibrate-refit" <<'STUB'
#!/usr/bin/env bash
standing() {
  if grep -q '^refused when=' "$1"; then echo 3; return; fi
  if grep -q " $1\$" "$GC_LOG" 2>/dev/null; then
    if grep -q '^verdict failure=' "$1"; then echo 3; else echo 6; fi
    return
  fi
  echo 4
}
case $1 in
  --guard-clear)
    if [[ $2 == --refusal-only ]]; then
      grep -q '^verdict failure=' "$3" || { echo "no negative verdict for this job" >&2; exit 2; }
      echo "refusal-only $3" >> "$GC_LOG"
    else
      grep -q '^refused when=' "$2" && { echo "guard-refused"; exit 1; }
      echo "plain $2" >> "$GC_LOG"
    fi ;;
  --status) s=$(standing "$2"); echo "status=$s"; exit "$s" ;;
  --standing) standing "$2" ;;
  *) exit 2 ;;
esac
STUB
cat > "$tmp/build/release/bin/pld-overlay2d-refit" <<'STUB'
#!/usr/bin/env bash
for a in "$@"; do
  if r=$(grep '^refused when=' "$a"); then echo "refit refused: the sitting was refused ($r); no fit is run"; exit 3; fi
done
echo "refit run=stub artifacts=$#"
exit "$("$(dirname "$0")/graph-calibrate-refit" --standing "$1")"
STUB
chmod +x "$tmp"/build/release/bin/* "$tmp/build/release/cpp/ir/pld-ir" "$tmp/cpp/gpu/testkit/run_battery.sh" "$tmp"/qbin/* \
  "$tmp"/tools/*

# expect <exit> <host> <mode> [VAR=value...]: runs check.sh and checks its exit.
expect() {
  local want=$1 host=$2 mode=$3
  shift 3
  : > "$tmp/calls"
  rm -f "$tmp/phase" "$tmp/phase.n"
  local got=0
  # TMPDIR defaults to the test's own: run_battery.sh's per-user lock lives under it, and a real battery of another
  # checkout on this host holds the one under /tmp.
  (cd "$tmp" && env TMPDIR="$tmp" "$@" PALLADION_GATE_HOST="$host" MODE="$mode" CALLS="$tmp/calls" PHASE="$tmp/phase" \
    bash cpp/render/overlay2d/check.sh "$tmp/out-$host-$mode" ${part-} ${scope-} ${harness-} > "$tmp/log" 2>&1) || got=$?
  if [[ $got != "$want" ]]; then
    echo "FAIL: $host $mode $*: exit $got, wanted $want"; cat "$tmp/log"; exit 1
  fi
}
calls() { paste -sd'|' "$tmp/calls"; }

expect 0 mac ok
[[ $(calls) == "metal cover skipped=|metal all skipped=|kosmickrisp cover skipped=|kosmickrisp all skipped=" ]] ||
  { echo "FAIL: mac runs: $(calls)"; exit 1; }
expect 0 mac ok PLD_N4_2D_EXECUTORS=metal
[[ $(calls) == "metal cover skipped=|metal all skipped=" ]] || { echo "FAIL: mac metal alone: $(calls)"; exit 1; }
expect 2 mac ok PLD_N4_2D_EXECUTORS=' , ,'
grep -q "PLD_N4_2D_EXECUTORS names no executor" "$tmp/log" && [[ -z $(calls) ]] ||
  { echo "FAIL: an executor list naming none must refuse before any battery: $(calls)"; cat "$tmp/log"; exit 1; }
expect 2 mac ok PLD_N4_2D_EXECUTORS=metal,vulkan
[[ -z $(calls) ]] || { echo "FAIL: an executor not the host's must refuse: $(calls)"; exit 1; }
# Packages only: the GPU part runs with no strips tool built, and the run says the CPU strips were not compared; not
# asked for, a missing strips tool refuses. `cpu` and W-math refuse it before anything runs.
strips=$tmp/build/release/bin/pld-overlay2d-strips
mv "$strips" "$strips.aside"
part=gpu scope=scenes harness=frames expect 0 mac ok PLD_N4_2D_PACKAGES_ONLY=1 PLD_N4_2D_EXECUTORS=metal
[[ $(calls) == "metal cover skipped=|metal all skipped=" ]] && grep -q "the CPU strips are not compared" "$tmp/log" ||
  { echo "FAIL: packages only: $(calls)"; cat "$tmp/log"; exit 1; }
part=gpu scope=scenes harness=frames expect 2 mac ok
mv "$strips.aside" "$strips"
part=cpu expect 2 mac ok PLD_N4_2D_PACKAGES_ONLY=1
expect 0 mac ok GTEST_REPEAT=0 GTEST_SHUFFLE=1 PALLADION_GPU_PIPELINED_RATE=1 PALLADION_GPU_FRAME_CHURN=1 \
  PALLADION_GPU_NO_VALIDATION=1 VK_DRIVER_FILES=/x PLD_OVERLAY2D_FAIL_REFERENCE=0 PLD_OVERLAY2D_REFERENCE=determinism
expect 1 mac dropcase
[[ $(calls) == "metal cover skipped=|kosmickrisp cover skipped=|kosmickrisp all skipped=" ]] ||
  { echo "FAIL: a failed covering battery must keep its executor's identity arms from running: $(calls)"; exit 1; }
grep -q "AnOverlayThatDrawsNothingWritesZeros did not pass once" "$tmp/log" || { echo "FAIL: dropcase not named"; exit 1; }
part=cover expect 0 mac ok
[[ $(calls) == "metal cover skipped=|kosmickrisp cover skipped=" ]] || { echo "FAIL: mac cover runs: $(calls)"; exit 1; }
part=identity expect 0 mac ok
[[ $(calls) == "metal all skipped=|kosmickrisp all skipped=" ]] || { echo "FAIL: mac identity runs: $(calls)"; exit 1; }
part=covering expect 2 mac ok
mkdir -p "$tmp/blobs" && : > "$tmp/blobs/W-math.pdl"
part=gpu scope=wmath expect 2 mac ok PLD_N4_2D_PACKAGES_ONLY=1 PALLADION_GATE_BLOBS="$tmp/blobs"
part=gpu scope=wmath expect 0 mac ok PALLADION_GATE_BLOBS="$tmp/blobs"
# W-math's validated cover: 1080p with every covering case, then 4K with node identity alone; identity over both.
[[ $(calls) == "metal cover skipped= pdl1|metal cover skipped= pdl2|metal all skipped= pdl1,2|kosmickrisp cover skipped= pdl1|kosmickrisp cover skipped= pdl2|kosmickrisp all skipped= pdl1,2" ]] ||
  { echo "FAIL: mac W-math runs: $(calls)"; exit 1; }
[[ -f $tmp/out-mac-ok/wmath/n4-2d-strips.jsonl ]] || { echo "FAIL: W-math's artifacts are not under wmath/"; exit 1; }
part=gpu scope=wmath expect 1 mac ok
part=gpu scope=other expect 2 mac ok
part=gpu scope=scenes harness=frames expect 0 l4 ok
[[ $(calls) == "vulkan cover skipped=|vulkan all skipped=" ]] || { echo "FAIL: l4 frames runs: $(calls)"; exit 1; }
[[ -f $tmp/out-l4-ok/frames/n4-2d-vulkan-cover.log ]] || { echo "FAIL: the frames harness's logs are not under frames/"; exit 1; }
grep -q 'Overlay2dFrames.TheControlEquals' "$tmp/out-l4-ok/frames/n4-2d-vulkan-identity.log" ||
  { echo "FAIL: the frames identity arm did not run its case"; exit 1; }
# The shape-signature lines go to the job's log alone: the artifact copy leaves them out and ends with their count; a
# run that printed none carries no count. Every run measures its artifact tree against the cap read from the gate.
expect 0 l4 ok STUB_SIG=3
cov=$tmp/out-l4-ok/n4-2d-vulkan-cover.log
[[ $(grep -c '^{"signature": ' "$tmp/log") == 3 ]] && ! grep -q '^{"signature": ' "$cov" &&
  [[ $(tail -1 "$cov") == "n4-2d: vulkan cover: 3 shape-signature lines left out of this copy (the job log has them)" ]] &&
  grep -q '^\[       OK \] Overlay2dCheck.NodeLevelIdentityWithTodaysResolve' "$cov" &&
  ! grep -q 'shape-signature' "$tmp/out-l4-ok/n4-2d-vulkan-identity.log" &&
  grep -qE "^n4-2d: artifacts [0-9]+ bytes \([0-9.]+ MiB\), within the near mark of 48\.0 MiB, three quarters of the gate's cap of 64 MiB\$" "$tmp/log" ||
  { echo "FAIL: the signature lines' artifact copy, or the guard's reading of the gate's cap"; cat "$tmp/log" "$cov"; exit 1; }
expect 1 mac missingcase
expect 1 mac skip
expect 1 l4 skip
expect 1 linux skip PALLADION_LAVAPIPE_ICD=
expect 0 linux skip PALLADION_LAVAPIPE_ICD="$tmp/examples/SUPPORTED"
[[ $(calls) == "lavapipe cover skipped=circle_area:its speech is not in the local blob store|lavapipe all skipped=circle_area:its speech is not in the local blob store" ]] ||
  { echo "FAIL: linux runs: $(calls)"; exit 1; }
grep -q "n4-2d: circle_area skipped: its speech is not in the local blob store" "$tmp/log" ||
  { echo "FAIL: the linux skip is not printed by name"; exit 1; }
expect 0 l4 ok

# Outside the gate check.sh makes its own daemon runtime directory (short, mode 700) and removes it; a set one is kept.
: > "$tmp/rt"
expect 0 l4 ok RT_LOG="$tmp/rt" PALLADION_RUNTIME_DIR=
read -r rt rtmode < "$tmp/rt"
[[ $rt == /tmp/pld-n4-2d-rt.* && $rtmode == 0o700 && ! -e $rt ]] ||
  { echo "FAIL: its own runtime directory: '$rt' mode $rtmode, left: $([[ -e $rt ]] && echo yes || echo no)"; exit 1; }
given=$(mktemp -d /tmp/pld-ct-rt.XXXXXX)  # short: under /tmp, as a gate's is
: > "$tmp/rt"
expect 0 l4 ok RT_LOG="$tmp/rt" PALLADION_RUNTIME_DIR="$given"
[[ $(cut -d' ' -f1 "$tmp/rt") == "$given" && -d $given ]] || { echo "FAIL: a given runtime directory"; exit 1; }
rmdir "$given"
# An inherited directory too long for the daemon's socket (this platform's limit: 103 bytes on macOS, 107 on Linux) is
# refused by name before anything runs; a short one is not.
long=/tmp/$(printf 'r%.0s' $(seq 1 60))
: > "$tmp/rt"
expect 1 l4 ok RT_LOG="$tmp/rt" PALLADION_RUNTIME_DIR="$long"
grep -q "the daemon runtime directory is too long for its socket: '$long'" "$tmp/log" ||
  { echo "FAIL: an over-long runtime directory not refused by name"; cat "$tmp/log"; exit 1; }
[[ ! -s $tmp/rt && ! -s $tmp/calls ]] || { echo "FAIL: something ran under an over-long runtime directory"; exit 1; }

# Another battery process holding run_battery.sh's lock is waited for, up to the bound, and the wait is said.
sleep 30 & holder=$!
echo "$holder" > "$tmp/palladion-gpu-battery-$(id -u).pid"
expect 1 l4 ok TMPDIR="$tmp" PLD_N4_2D_LOCK_WAIT_S=5
[[ ! -s $tmp/calls ]] && grep -q "still holds the GPU after 5 s; not starting" "$tmp/log" ||
  { echo "FAIL: a held lock past its bound: $(calls)"; cat "$tmp/log"; exit 1; }
kill "$holder"; wait "$holder" 2>/dev/null || true
sleep 6 & holder=$!
echo "$holder" > "$tmp/palladion-gpu-battery-$(id -u).pid"
expect 0 l4 ok TMPDIR="$tmp" PLD_N4_2D_LOCK_WAIT_S=60
grep -q "waiting for an earlier battery process ($holder" "$tmp/log" && grep -q "the battery lock cleared after" "$tmp/log" &&
  [[ $(calls) == "vulkan cover skipped=|vulkan all skipped=" ]] || { echo "FAIL: a lock that clears: $(calls)"; cat "$tmp/log"; exit 1; }
rm -f "$tmp/palladion-gpu-battery-$(id -u).pid"

# The sweep: Metal alone on mac (validated, then timed), no CPU part and no packages; its fit is read from the timed
# log (the stub's holds none, so the job fails by name). The judge: Metal alone over the corpus. Elsewhere refused.
: > "$tmp/calls"
q=(PATH="$tmp/qbin:$PATH" PLD_GPU_QUIET_HOST="$tmp/qhost" PLD_GPU_QUIET_SAMPLE_GAP=0)  # a quiet machine unless a case says otherwise
part=gpu scope=scenes harness=sweep expect 1 mac ok "${q[@]}"
[[ $(calls) == "metal cover skipped=|metal all skipped=" ]] || { echo "FAIL: mac sweep runs: $(calls)"; exit 1; }
grep -q "the sweep's timed log holds no fit" "$tmp/log" || { echo "FAIL: the sweep's fit was not looked for"; cat "$tmp/log"; exit 1; }
grep -q "the sitting wrote no complete artifact at .*/sweep/n4-2d-sweep-points-simple.txt" "$tmp/log" &&
  grep -q "the sitting wrote no complete artifact at .*/sweep/n4-2d-sweep-points-complex.txt" "$tmp/log" ||
  { echo "FAIL: the sweep's artifact was not looked for"; cat "$tmp/log"; exit 1; }
[[ -f $tmp/out-mac-ok/sweep/n4-2d-sweep-fit.txt ]] || { echo "FAIL: the sweep's fit is not under sweep/"; exit 1; }
part=gpu scope=scenes harness=sweep expect 2 l4 ok
part=gpu scope=scenes harness=judge expect 0 mac ok "${q[@]}"
[[ $(calls) == "metal cover skipped=|metal all skipped=" ]] || { echo "FAIL: mac judge runs: $(calls)"; exit 1; }

# gpu-quiet around a timed run, end to end through check.sh's sweep (and the judge's) path under the measure lock.
# The boundary cut's sitting writes an artifact a row: $art the simple row's, $art2 the complex row's.
art=$tmp/out-mac-ok/sweep/n4-2d-sweep-points-simple.txt
art2=$tmp/out-mac-ok/sweep/n4-2d-sweep-points-complex.txt
sweep_run() {  # sweep_run <exit> [VAR=value...]: the sweep job on mac with a sitting that writes its fit and artifacts
  local want=$1
  shift
  rm -f "$art" "$art2" "$tmp/gc"
  part=gpu scope=scenes harness=sweep expect "$want" mac "${smode:-ok}" "${q[@]}" STUB_SITTING=1 GC_LOG="$tmp/gc" "$@"
}
# BEFORE: refused with exit 75 by name (R1, then R2 by name and by a build tree's bin/, R3), nothing measured: the
# validated run alone ran, no artifact, no refit. The gate reads 75 as the job's failure (tools/lib/gate.py: any exit
# but 0 is "fail"), never as a skip.
refused_before() {  # refused_before <harness> <line> [VAR=value...]
  local h=$1 line=$2
  shift 2
  rm -f "$art" "$art2"
  part=gpu scope=scenes harness=$h expect 75 mac ok "${q[@]}" STUB_SITTING=1 "$@"
  [[ $(calls) == "metal cover skipped=" && ! -e $art && ! -e $art2 ]] && grep -qxF "$line" "$tmp/log" &&
    grep -q "the timed run is refused before it starts (gpu-quiet); nothing was measured" "$tmp/log" &&
    ! grep -q "refit" "$tmp/log" || { echo "FAIL: $h refused before ($line): $(calls)"; cat "$tmp/log"; exit 1; }
}
refused_before sweep "refused: gpu-quiet before: R1: palladiond pid 77 (/x/build/release/bin/palladiond, runtime directory unknown)" \
  QPS_BEFORE="77 1 /x/build/release/bin/palladiond"
refused_before sweep "refused: gpu-quiet before: R2: pid 78 /y/pld_overlay2d_test" \
  QPS_BEFORE="78 1 /y/pld_overlay2d_test\n79 1 /usr/bin/ssh"
refused_before judge "refused: gpu-quiet before: R2: pid 80 $tmp/build/release/bin/probe" \
  QPS_BEFORE="80 1 $tmp/build/release/bin/probe"
refused_before sweep "refused: gpu-quiet before: R3: Device Utilization % 40, above 5" \
  QUTIL_BEFORE=40
refused_before sweep "refused: gpu-quiet before: R3: Device Utilization % 9, above 5" \
  QUTIL_BEFORE="0 71 9 30 2"
refused_before sweep "refused: gpu-quiet before: R3: the GPU's utilization did not read" QUTIL_BEFORE=
# Each sample is the largest over every accelerator: 0 on one, 9 on the other, five times.
refused_before sweep "refused: gpu-quiet before: R3: Device Utilization % 9, above 5" \
  QUTIL_BEFORE="0+9"
# By executable, never argv: a daemon ps names only "(palladiond)" (a process a working scan omits keeps its ps name),
# and a binary launched as ./probe whose executable lsof names under a Palladion build tree.
refused_before sweep "refused: gpu-quiet before: R1: palladiond pid 85 ((palladiond), runtime directory unknown)" \
  QPS_BEFORE="85 1 (palladiond)"
refused_before sweep "refused: gpu-quiet before: R2: pid 86 $tmp/build/release/cpp/render/probe" \
  QPS_BEFORE="86 1 ./probe" QLSOF_BEFORE="86 $tmp/build/release/cpp/render/probe"
# A process table without the script's own pid refuses (R1).
refused_before sweep "refused: gpu-quiet before: R1: the process table did not read" QPS_NOSELF=1
# An executable scan that failed (no p/n records at all; no lsof, read as its 127) refuses as R1: nothing is known.
refused_before sweep "refused: gpu-quiet before: R1: the process table did not read (lsof: exit 1, no p/n records)" \
  QLSOF_FAIL=1
refused_before sweep "refused: gpu-quiet before: R1: the process table did not read (lsof: not found)" QLSOF_FAIL=127
# AFTER (R1, R2): the job fails, the artifact is marked refused by its refused line, and the refit refuses it (exit 3).
refused_after() {  # refused_after <line> <artifact's last line> [VAR=value...]
  local line=$1 marked=$2
  shift 2
  sweep_run 1 "$@"
  [[ $(calls) == "metal cover skipped=|metal all skipped=" && $(tail -1 "$art") == "$marked" ]] &&
    [[ $(tail -1 "$art2") == "$marked" ]] &&
    [[ $(tail -3 "$art" | head -2) == "end points=0" ]] &&
    grep -qxF "$line" "$tmp/log" && grep -q "the sitting's artifact $art is marked refused" "$tmp/log" &&
    grep -q "the sitting's artifact $art2 is marked refused" "$tmp/log" &&
    grep -q "n4-2d: refit (.*): exit 3; refit refused: the sitting was refused" "$tmp/log" &&
    grep -q "the timed run is refused after it (gpu-quiet)" "$tmp/log" &&
    ! grep -q "the refit of .* exited\|guard-cleared" "$tmp/log" && [[ ! -s $tmp/gc ]] ||
    { echo "FAIL: refused after ($line)"; cat "$tmp/log"; exit 1; }
}
refused_after "refused: gpu-quiet after: R1: palladiond pid 81 (/z/palladiond, runtime directory unknown)" \
  "refused when=after rule=R1 found=palladiond%20pid%2081%20(/z/palladiond%2C%20runtime%20directory%20unknown)" \
  QPS_AFTER="81 1 /z/palladiond"
refused_after "refused: gpu-quiet after: R2: pid 82 /z/graph-calibrate-refit" \
  "refused when=after rule=R2 found=pid%2082%20/z/graph-calibrate-refit" \
  QPS_AFTER="82 1 /z/graph-calibrate-refit"
# A timed battery that fails after sealing its artifact still gets the AFTER read: refused, the artifact is marked and
# the job fails; quiet, the job fails on the battery alone, the artifact unmarked and unfitted.
sweep_run 1 STUB_SITTING=fail QPS_AFTER="81 1 /z/palladiond"
[[ $(tail -1 "$art") == "refused when=after rule=R1 found="* ]] && [[ $(tail -1 "$art2") == "refused when=after rule=R1 found="* ]] &&
  [[ ! -s $tmp/gc ]] && grep -q "the sitting's artifact .* is marked refused" "$tmp/log" &&
  grep -q "the timed run is refused after it (gpu-quiet)" "$tmp/log" ||
  { echo "FAIL: a failed timed battery must still be read after"; cat "$tmp/log"; exit 1; }
sweep_run 1 STUB_SITTING=fail
[[ $(tail -1 "$art") == "end points=0" && $(tail -1 "$art2") == "end points=0" ]] && grep -q "gpu-quiet after:" "$tmp/log" &&
  ! grep -q "marked refused\|the sitting's fit\|guard-cleared" "$tmp/log" && [[ ! -s $tmp/gc ]] &&
  [[ $(grep -c "the sitting's artifact stays uncleared (pending): the timed battery exited 1" "$tmp/log") == 2 ]] &&
  grep -q "standing (graph-calibrate-refit --status): exit 4" "$tmp/log" &&
  { "$tmp/build/release/bin/graph-calibrate-refit" --status "$art" > /dev/null; [[ $? == 4 ]]; } &&
  { "$tmp/build/release/bin/graph-calibrate-refit" --status "$art2" > /dev/null; [[ $? == 4 ]]; } ||
  { echo "FAIL: a failed timed battery, quiet after: no clearance, pending (4)"; cat "$tmp/log"; exit 1; }
# A battery that passed with a refused sweep verdict: cleared, but the artifact reads refused (3) and the refit exits 3,
# so the job fails by name.
sweep_run 1 STUB_SITTING=refused0
[[ $(cat "$tmp/gc") == "plain $art"$'\n'"plain $art2" ]] && grep -q "n4-2d: refit (.*): exit 3; refit run=stub artifacts=2" "$tmp/log" &&
  grep -q "standing (graph-calibrate-refit --status $art): exit 3" "$tmp/log" &&
  grep -q "$art reads exit 3, not chain owed (6): the sitting did not pass" "$tmp/log" &&
  grep -q "$art2 reads exit 3, not chain owed (6): the sitting did not pass" "$tmp/log" ||
  { echo "FAIL: a refused sweep verdict must fail the job"; cat "$tmp/log"; exit 1; }
# A refused verdict whose battery failed on it, the after-read quiet: the refusal-only clearance alone (never a plain
# one) exposes it as refused (3), and the job fails.
sweep_run 1 STUB_SITTING=refused
[[ $(cat "$tmp/gc") == "refusal-only $art"$'\n'"refusal-only $art2" ]] && grep -q "its refused verdict is exposed" "$tmp/log" &&
  grep -q "standing (graph-calibrate-refit --status): exit 3" "$tmp/log" && ! grep -q "guard-cleared" "$tmp/log" ||
  { echo "FAIL: a refused verdict under a failed battery: refusal-only, refused (3)"; cat "$tmp/log"; exit 1; }
# AFTER, with an artifact the refused line does not append to: it is removed, never left complete and unmarked; no
# refit runs.
smode=ok sweep_run 1 STUB_SITTING=readonly QPS_AFTER="81 1 /z/palladiond"
[[ ! -e $art && ! -e $art2 ]] && grep -q "the sitting's artifact $art was removed: it could not be marked refused" "$tmp/log" &&
  grep -q "the sitting's artifact $art2 was removed: it could not be marked refused" "$tmp/log" &&
  ! grep -q "refit" "$tmp/log" && grep -q "the timed run is refused after it (gpu-quiet)" "$tmp/log" ||
  { echo "FAIL: an unmarkable refused artifact"; ls -l "$art" "$art2" 2>&1; cat "$tmp/log"; exit 1; }
# Quiet: under the measure lock, the validated run, then the timed run, then the fit and the artifact, then the refit
# (exit 0), and the job passes; the job's own daemon (its --socket under the job's runtime directory) is excluded, a high
# utilization AFTER and a changed client set are logged and never refuse.
sweep_run 0 QPS_BEFORE="83 1 $tmp/build/release/bin/palladiond\n84 1 $tmp/other/build/release/bin/probe" \
  QPS_AFTER="83 1 $tmp/build/release/bin/palladiond" QOWN_PID=83 QUTIL_BEFORE="71 0 0 0 0" QUTIL_AFTER=90 \
  QCLI_AFTER='pid 1, WindowServer\npid 2, Safari'
[[ $(calls) == "metal cover skipped=|metal all skipped=" && $(tail -1 "$art") == "end points=0" ]] &&
  [[ $(tail -1 "$art2") == "end points=0" ]] && grep -qx "measure: 900" "$tmp/log" &&
  grep -qF "gpu-quiet before: palladiond pid 83 the job's own: $tmp/build/release/bin/palladiond" "$tmp/log" &&
  grep -qx "gpu-quiet before: device utilization sample 1: 71" "$tmp/log" &&
  grep -qx "gpu-quiet before: device utilization sample 5: 0" "$tmp/log" &&
  grep -qx "gpu-quiet before: device utilization 0 % (the median of 71 0 0 0 0)" "$tmp/log" &&
  grep -qx "gpu-quiet after: device utilization 90 % (median of five)" "$tmp/log" &&
  grep -qx "gpu-quiet before: mediaanalysisd cpu 0.0 %" "$tmp/log" &&
  grep -qx "gpu-quiet after: mediaanalysisd cpu 0.0 %" "$tmp/log" &&
  grep -qx "gpu-quiet after: gpu client added pid 2, Safari" "$tmp/log" &&
  grep -q "the sitting's artifact: .*n4-2d-sweep-points-simple.txt (0 points)" "$tmp/log" &&
  grep -q "the sitting's artifact: .*n4-2d-sweep-points-complex.txt (0 points)" "$tmp/log" &&
  grep -q "n4-2d: refit (.*): exit 6; refit run=stub artifacts=2" "$tmp/log" && ! grep -q "^refused\|marked refused" "$tmp/log" &&
  [[ $(cat "$tmp/gc") == "plain $art"$'\n'"plain $art2" ]] && grep -q "the sitting's artifact is guard-cleared" "$tmp/log" &&
  grep -q "the sitting's artifact standing (graph-calibrate-refit --status $art): exit 6" "$tmp/log" &&
  grep -q "the sitting's artifact standing (graph-calibrate-refit --status $art2): exit 6" "$tmp/log" &&
  (($(grep -n "gpu-quiet after:" "$tmp/log" | tail -1 | cut -d: -f1) < $(grep -n "guard-cleared" "$tmp/log" | head -1 | cut -d: -f1))) ||
  { echo "FAIL: a quiet sitting"; cat "$tmp/log"; exit 1; }
# The artifact guard, under a gate whose cap is 1 MiB (a near mark of 768 KiB): past the mark, diagnostic files are
# dropped largest first until the tree is within it, never a sealed point file however large (the simple row's here is
# the largest file), each drop said and noted; the job keeps its exit. With the sealed files alone past the mark the job
# fails by name and they stay. A gate file the cap does not read from is said, and 64 MiB taken.
cp "$tmp/tools/lib/gate.py" "$tmp/gate.py.real"
printf 'ARTIFACT_CAP_MIB = 1  # a node'"'"'s artifacts\n' > "$tmp/tools/lib/gate.py"
rm -rf "$tmp/out-mac-ok"
sweep_run 0 STUB_SEALED_PAD=680000 STUB_DIAG="120000 110000 1000"
d=$tmp/out-mac-ok/sweep/metal-timed
[[ -f $art && $(wc -c < "$art") -gt 680000 && -f $art2 && ! -e $d/diag-120000.bin && ! -e $d/diag-110000.bin ]] &&
  [[ -f $d/diag-1000.bin && -f $tmp/out-mac-ok/sweep/n4-2d-sweep-refit.txt && -f $tmp/out-mac-ok/sweep/n4-2d-sweep-fit.txt ]] &&
  grep -q "past the near mark of 0.8 MiB, three quarters of the gate's cap of 1 MiB: diagnostic files dropped, largest first" "$tmp/log" &&
  [[ $(grep '^n4-2d: dropped ' "$tmp/log" | paste -sd'|' -) == "n4-2d: dropped sweep/metal-timed/diag-120000.bin (120000 bytes)|n4-2d: dropped sweep/metal-timed/diag-110000.bin (110000 bytes)" ]] &&
  [[ $(cat "$tmp/out-mac-ok/n4-2d-artifacts-dropped.txt") == "dropped sweep/metal-timed/diag-120000.bin (120000 bytes)"$'\n'"dropped sweep/metal-timed/diag-110000.bin (110000 bytes)" ]] &&
  grep -q "after the drops, the sealed point files ([0-9]* bytes) kept" "$tmp/log" ||
  { echo "FAIL: the guard's drops"; ls -lR "$tmp/out-mac-ok"; cat "$tmp/log"; exit 1; }
rm -rf "$tmp/out-mac-ok"
sweep_run 1 STUB_SEALED_PAD=900000 STUB_DIAG=1000
[[ -f $art && $(wc -c < "$art") -gt 900000 && -f $art2 && ! -e $tmp/out-mac-ok/sweep/metal-timed/diag-1000.bin ]] &&
  grep -q "past the near mark of 0.8 MiB, three quarters of the gate's cap of 1 MiB: only the sealed point files are left (sealed point files [0-9]* bytes); the job fails" "$tmp/log" &&
  grep -q "n4-2d: refit (.*): exit 6" "$tmp/log" ||
  { echo "FAIL: sealed point files past the near mark must fail the job by name and stay"; cat "$tmp/log"; exit 1; }
rm -f "$tmp/tools/lib/gate.py"
expect 0 l4 ok
grep -qx "n4-2d: the gate's artifact cap did not read from tools/lib/gate.py; taking 64 MiB" "$tmp/log" ||
  { echo "FAIL: an unread cap"; cat "$tmp/log"; exit 1; }
mv "$tmp/gate.py.real" "$tmp/tools/lib/gate.py"
# A validated run that fails: the timed run never starts (no gpu-quiet read, no artifact) and the job fails.
smode=failcover sweep_run 1
[[ $(calls) == "metal cover skipped=" && ! -e $tmp/out-mac-failcover/sweep/n4-2d-sweep-points-simple.txt ]] && ! grep -q "gpu-quiet" "$tmp/log" &&
  grep -q "the validated covering battery failed" "$tmp/log" || { echo "FAIL: a failed validated sweep"; cat "$tmp/log"; exit 1; }

# The real launcher (cpp/gpu/testkit/run_battery.sh, taking its macOS branch under a uname that says Darwin) with a
# harness stub that records the switches its process starts with: the covering run under Metal's validation, the
# identity run on metal with none of Metal's switches and the layer's off.
cp "$here/../../gpu/testkit/run_battery.sh" "$tmp/cpp/gpu/testkit/run_battery.sh"
mkdir -p "$tmp/fakebin"
printf '#!/bin/sh\necho Darwin\n' > "$tmp/fakebin/uname"
cat > "$tmp/build/release/bin/pld-overlay2d-check" <<'STUB'
#!/usr/bin/env bash
if [[ ${1-} == --gtest_list_tests ]]; then
  printf 'Overlay2dCheck.\n  NodeLevelIdentityWithTodaysResolve\n  AForcedCutToTheFinestChunkGivesEqualBytes\n  ACutStraddlingTheListBoundaryGivesEqualBytes\n'
  printf '  AFusedGridPastOneRowGivesEqualBytes\n  TheBoundaryCutGivesEqualBytes\n  EveryWideTileWidthGivesEqualBytes\n'
  printf '  AnOverlayThatDrawsNothingWritesZeros\n  TwoPoisonPatternsGiveEqualProducts\n'
  printf '  EachNegativeControlFailsItsOwnComparisonOnly\n'
  exit 0
fi
echo "$PALLADION_GPU_EXECUTOR $PLD_OVERLAY2D_FRAMES mtl=${MTL_DEBUG_LAYER-}${MTL_SHADER_VALIDATION-}${MTL_DEBUG_LAYER_ERROR_MODE-} novalidation=${PALLADION_GPU_NO_VALIDATION-}" >> "$CALLS"
n=0
for t in ${GTEST_FILTER//:/ }; do echo "[       OK ] $t (1 ms)"; n=$((n + 1)); done
echo "[==========] $n tests from 1 test suite ran. (5 ms total)"
STUB
chmod +x "$tmp/fakebin/uname" "$tmp/build/release/bin/pld-overlay2d-check" "$tmp/cpp/gpu/testkit/run_battery.sh"
expect 0 mac ok PATH="$tmp/fakebin:$PATH" TMPDIR="$tmp" PALLADION_KOSMICKRISP_ICD="$tmp/examples/SUPPORTED"
[[ $(calls) == "metal cover mtl=11assert novalidation=|metal all mtl= novalidation=1|kosmickrisp cover mtl= novalidation=|kosmickrisp all mtl= novalidation=1" ]] ||
  { echo "FAIL: the real launcher's children: $(calls)"; exit 1; }
# n4-2d-resit-rehearsal is n4-2d-resit with "export PLD_REHEARSAL=1; " before its run line and nothing else, so the
# rehearsal rehearses the real job.
python3 -I - "$here/../../../ci/jobs.d/n4-2d.toml" <<'PY' || { echo "FAIL: n4-2d-resit-rehearsal is not n4-2d-resit"; exit 1; }
import sys, tomllib
with open(sys.argv[1], "rb") as f:
    jobs = {j["name"]: j for j in tomllib.load(f)["job"]}
real, rehearsal = dict(jobs["n4-2d-resit"]), dict(jobs["n4-2d-resit-rehearsal"])
prefix = "export PLD_REHEARSAL=1; "
if not rehearsal["run"].startswith(prefix):
    sys.exit("its run line does not start with " + repr(prefix))
rehearsal["run"] = rehearsal["run"][len(prefix):]
rehearsal["name"] = real["name"]
differ = sorted(k for k in set(real) | set(rehearsal) if real.get(k) != rehearsal.get(k))
if differ:
    sys.exit("they differ in " + ", ".join(differ))
PY
# n4-2d-resit's run line, run as the gate runs it against a stub check.sh: the sitting first, then the cover on Metal
# alone; a sitting that did not pass ends the job without the cover; a cover that failed fails the job after the sitting.
resit=$tmp/resit
mkdir -p "$resit/cpp/render/overlay2d"
cat > "$resit/cpp/render/overlay2d/check.sh" <<'STUB'
#!/usr/bin/env bash
shift
echo "$* executors=${PLD_N4_2D_EXECUTORS-}" >> "$RESIT_CALLS"
case "$*" in *sweep) exit "$SITTING_RC" ;; cover) exit "$COVER_RC" ;; *) exit 99 ;; esac
STUB
chmod +x "$resit/cpp/render/overlay2d/check.sh"
python3 -I -c 'import sys, tomllib; print([j for j in tomllib.load(open(sys.argv[1], "rb"))["job"] if j["name"] == "n4-2d-resit"][0]["run"])' \
  "$here/../../../ci/jobs.d/n4-2d.toml" > "$resit/run"
resit_job() {  # <sitting's exit> <cover's exit> <the job's exit> <the calls>
  local got=0
  rm -f "$resit/calls"
  (cd "$resit" && env -u PLD_N4_2D_EXECUTORS PALLADION_ARTIFACTS="$resit/artifacts" RESIT_CALLS="$resit/calls" SITTING_RC="$1" \
    COVER_RC="$2" bash -o pipefail -ec "$(cat run)") > "$resit/log" 2>&1 || got=$?
  [[ $got == "$3" && $(paste -sd'|' - < "$resit/calls") == "$4" ]] ||
    { echo "FAIL: n4-2d-resit with a sitting of exit $1 and a cover of exit $2: exit $got, calls $(paste -sd'|' - < "$resit/calls")"; cat "$resit/log"; exit 1; }
}
resit_job 0 0 0 "gpu scenes sweep executors=|cover executors=metal"
resit_job 1 0 1 "gpu scenes sweep executors="
resit_job 75 0 75 "gpu scenes sweep executors="
resit_job 0 1 1 "gpu scenes sweep executors=|cover executors=metal"
echo "ok: check.sh runs every case once per executor, clears overrides, requires every scene on mac and l4;" \
  "makes its own runtime directory outside the gate and waits for another battery's lock;" \
  "metal's unvalidated arm starts without Metal's validation switches through the real launcher;" \
  "the sweep and the judge run Metal alone on mac, validated before timed, and the sweep's fit is read from its timed log;" \
  "the battery logs' artifact copies leave out the shape-signature lines; the artifact tree is kept within three" \
  "quarters of the gate's cap by dropping diagnostics largest first, never a sealed point file, or the job fails by name;" \
  "gpu-quiet refuses a timed run by name before it (exit 75: a foreign palladiond or Palladion binary, a busy GPU, an" \
  "executable scan that failed) or after it (a foreign palladiond or binary: its artifact marked refused after a" \
  "newline, the refit refusing it, or removed where the line does not append), and a quiet sitting" \
  "runs validated, timed, artifact, guard clearance (only after a battery that exited 0 and a quiet after-read), refit" \
  "and status under the measure lock; n4-2d-resit-rehearsal is n4-2d-resit but for PLD_REHEARSAL=1; n4-2d-resit runs" \
  "the sitting first and the cover after a sitting that passed"

