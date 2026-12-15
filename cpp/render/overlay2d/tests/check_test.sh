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
printf 'vertex_form\ncircle_area  # narrated\n' > "$tmp/examples/SUPPORTED"
for exe in pld-overlay2d-strips palladiond; do printf '#!/bin/sh\nexit 0\n' > "$tmp/build/release/bin/$exe"; done
printf '#!/bin/sh\nexit 0\n' > "$tmp/build/release/cpp/ir/pld-ir"
cat > "$tmp/build/release/bin/pld-overlay2d-check" <<'STUB'
#!/usr/bin/env bash
[[ $1 == --gtest_list_tests ]] || exit 2
printf 'Overlay2dCheck.\n  NodeLevelIdentityWithTodaysResolve\n  AForcedCutToTheFinestChunkGivesEqualBytes\n'
printf '  EveryWideTileWidthGivesEqualBytes\n'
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
echo "== $e"
n=0
for t in ${GTEST_FILTER//:/ }; do
  [[ $MODE == dropcase && $e == metal && $t == *DrawsNothing* ]] && continue
  echo "[       OK ] $t (1 ms)"
  n=$((n + 1))
done
echo "[==========] $n tests from 1 test suite ran. (5 ms total)"
STUB
chmod +x "$tmp"/build/release/bin/* "$tmp/build/release/cpp/ir/pld-ir" "$tmp/cpp/gpu/testkit/run_battery.sh"

# expect <exit> <host> <mode> [VAR=value...]: runs check.sh and checks its exit.
expect() {
  local want=$1 host=$2 mode=$3
  shift 3
  : > "$tmp/calls"
  local got=0
  (cd "$tmp" && env "$@" PALLADION_GATE_HOST="$host" MODE="$mode" CALLS="$tmp/calls" \
    bash cpp/render/overlay2d/check.sh "$tmp/out-$host-$mode" ${part-} ${scope-} ${harness-} > "$tmp/log" 2>&1) || got=$?
  if [[ $got != "$want" ]]; then
    echo "FAIL: $host $mode $*: exit $got, wanted $want"; cat "$tmp/log"; exit 1
  fi
}
calls() { paste -sd'|' "$tmp/calls"; }

expect 0 mac ok
[[ $(calls) == "metal cover skipped=|metal all skipped=|kosmickrisp cover skipped=|kosmickrisp all skipped=" ]] ||
  { echo "FAIL: mac runs: $(calls)"; exit 1; }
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
part=gpu scope=scenes harness=sweep expect 1 mac ok
[[ $(calls) == "metal cover skipped=|metal all skipped=" ]] || { echo "FAIL: mac sweep runs: $(calls)"; exit 1; }
grep -q "the sweep's timed log holds no fit" "$tmp/log" || { echo "FAIL: the sweep's fit was not looked for"; cat "$tmp/log"; exit 1; }
grep -q "the sitting wrote no complete artifact at .*/sweep/n4-2d-sweep-points.txt" "$tmp/log" ||
  { echo "FAIL: the sweep's artifact was not looked for"; cat "$tmp/log"; exit 1; }
[[ -f $tmp/out-mac-ok/sweep/n4-2d-sweep-fit.txt ]] || { echo "FAIL: the sweep's fit is not under sweep/"; exit 1; }
part=gpu scope=scenes harness=sweep expect 2 l4 ok
part=gpu scope=scenes harness=judge expect 0 mac ok
[[ $(calls) == "metal cover skipped=|metal all skipped=" ]] || { echo "FAIL: mac judge runs: $(calls)"; exit 1; }

# The real launcher (cpp/gpu/testkit/run_battery.sh, taking its macOS branch under a uname that says Darwin) with a
# harness stub that records the switches its process starts with: the covering run under Metal's validation, the
# identity run on metal with none of Metal's switches and the layer's off.
cp "$here/../../gpu/testkit/run_battery.sh" "$tmp/cpp/gpu/testkit/run_battery.sh"
mkdir -p "$tmp/fakebin"
printf '#!/bin/sh\necho Darwin\n' > "$tmp/fakebin/uname"
cat > "$tmp/build/release/bin/pld-overlay2d-check" <<'STUB'
#!/usr/bin/env bash
if [[ ${1-} == --gtest_list_tests ]]; then
  printf 'Overlay2dCheck.\n  NodeLevelIdentityWithTodaysResolve\n  AForcedCutToTheFinestChunkGivesEqualBytes\n'
  printf '  EveryWideTileWidthGivesEqualBytes\n'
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
echo "ok: check.sh runs every case once per executor, clears overrides, requires every scene on mac and l4;" \
  "makes its own runtime directory outside the gate and waits for another battery's lock;" \
  "metal's unvalidated arm starts without Metal's validation switches through the real launcher;" \
  "the sweep and the judge run Metal alone on mac, validated before timed, and the sweep's fit is read from its timed log"

