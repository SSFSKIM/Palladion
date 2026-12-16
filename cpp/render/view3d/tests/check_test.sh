#!/usr/bin/env bash
# Each native job has a fixed list of required cases. Neither a skip nor a pass from a
# different executor is evidence, and no GPU work follows a failed first case.
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$(dirname "$0")/../check.sh" "$tmp/check.sh"
mkdir -p "$tmp/cpp/gpu/testkit"
cd "$tmp"
export TMPDIR="$tmp"
export PALLADION_MEASURE_LOCK_FILE="$tmp/measure"
export MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 VK_INSTANCE_LAYERS=bad VK_DRIVER_FILES=bad
export PALLADION_GPU_EXECUTOR=trace-apple PALLADION_GPU_API_VALIDATION_ONLY=1 PALLADION_GPU_MUTATIONS=1
cat > cpp/gpu/testkit/run_battery.sh <<'STUB'
#!/usr/bin/env bash
set -eu
echo "$GTEST_FILTER" >> calls
[[ "$PALLADION_BATTERY_EXECUTORS" == "$expected" && "$2" == "out dir/$GTEST_FILTER" ]]
[[ -z ${PALLADION_GPU_NO_VALIDATION-}${PALLADION_GPU_FRAME_CHURN-}${PALLADION_GPU_PIPELINED_RATE-}${GTEST_TOTAL_SHARDS-} ]]
[[ -z ${PALLADION_VIEW_TIMING-} ]]
echo "== $expected"
exec ./stub
STUB
cat > bin <<'STUB'
#!/usr/bin/env bash
set -eu
echo "$GTEST_FILTER" >> calls
[[ "$PALLADION_GPU_EXECUTOR" == "$expected" && "$PALLADION_GPU_NO_VALIDATION" == 1 ]]
[[ "$PALLADION_VIEW_TIMING" == 1 && "$PALLADION_REQUIRE_GPU" == 1 && "$VK_LOADER_LAYERS_DISABLE" == '~implicit~' ]]
[[ -z ${MTL_DEBUG_LAYER-}${MTL_SHADER_VALIDATION-}${VK_INSTANCE_LAYERS-}${VK_DRIVER_FILES-}${GTEST_TOTAL_SHARDS-} ]]
[[ -z ${PALLADION_GPU_MUTATIONS-}${PALLADION_GPU_API_VALIDATION_ONLY-} ]]
[[ $(cat "$TMPDIR/palladion-gpu-battery-$(id -u).pid") == $$ ]]
exec ./stub
STUB
cat > stub <<'STUB'
#!/usr/bin/env bash
set -eu
if [[ $mode == fail ]]; then exit 1; fi
if [[ $mode == skip ]]; then echo "[  SKIPPED ] $GTEST_FILTER"; exit 0; fi
if [[ $mode == other && ( $GTEST_FILTER == *ForecastViews || $GTEST_FILTER == *CapacityViews || $GTEST_FILTER == *PolicyViews || $GTEST_FILTER == *RequestedViews || $GTEST_FILTER == *MixedFrames || $GTEST_FILTER == *DeepColour* || $GTEST_FILTER == *LearnedViews || $GTEST_FILTER == *RecycledViews || $GTEST_FILTER == *LargeColour || $GTEST_FILTER == *RequestSlope || $GTEST_FILTER == *RelightEdits || $GTEST_FILTER == *PackedHistory || $GTEST_FILTER == *PictureReuse || $GTEST_FILTER == *FixedLight || $GTEST_FILTER == *PressureOneMesh ) ]]; then echo "[       OK ] ViewControl.Other"; exit 0; fi
echo "[       OK ] $GTEST_FILTER (3 ms)"
STUB
chmod +x cpp/gpu/testkit/run_battery.sh bin stub
export PALLADION_GPU_NO_VALIDATION=1 PALLADION_GPU_FRAME_CHURN=1 PALLADION_GPU_PIPELINED_RATE=1 GTEST_TOTAL_SHARDS=2
export expected mode PALLADION_GATE_HOST
for PALLADION_GATE_HOST in l4 mac; do
  expected=vulkan
  if [[ $PALLADION_GATE_HOST == mac ]]; then expected=metal; fi
  for job in pixels pressure timing cycle learn interval mixed forecast capacity policy requested slope slope-time colour relight picture factors history; do
    for mode in good fail skip other; do
      : > calls
      rc=0
      bash check.sh ./bin "out dir" "$job" >log 2>&1 || rc=$?
      if [[ $mode == good ]]; then
        [[ $rc == 0 ]] || { cat log; exit 1; }
        if [[ $job == timing ]]; then
          diff -u - calls <<'CASES'
ViewTiming.PressureManyDraws
ViewTiming.PressureOneMesh
CASES
        elif [[ $job == interval ]]; then
          diff -u - calls <<'CASES'
ViewTiming.RecycledViews
CASES
        elif [[ $job == learn ]]; then
          diff -u - calls <<'CASES'
ViewControl.LearnedViews
CASES
        elif [[ $job == cycle ]]; then
          diff -u - calls <<'CASES'
ViewControl.RecycledViews
CASES
        elif [[ $job == factors ]]; then
          diff -u - calls <<'CASES'
ViewControl.FixedLight
CASES
        elif [[ $job == history ]]; then
          diff -u - calls <<'CASES'
ViewControl.PackedHistory
CASES
        elif [[ $job == picture ]]; then
          diff -u - calls <<'CASES'
ViewControl.PictureReuse
CASES
        elif [[ $job == relight ]]; then
          diff -u - calls <<'CASES'
ViewControl.RelightEdits
CASES
        elif [[ $job == colour ]]; then
          diff -u - calls <<'CASES'
ViewControl.LargeColour
CASES
        elif [[ $job == slope-time ]]; then
          diff -u - calls <<'CASES'
ViewTiming.RequestSlope
CASES
        elif [[ $job == slope ]]; then
          diff -u - calls <<'CASES'
ViewControl.RequestSlope
CASES
        elif [[ $job == requested ]]; then
          diff -u - calls <<'CASES'
ViewControl.RequestedViews
CASES
        elif [[ $job == policy ]]; then
          diff -u - calls <<'CASES'
ViewControl.PolicyViews
CASES
        elif [[ $job == capacity ]]; then
          diff -u - calls <<'CASES'
ViewControl.CapacityViews
CASES
        elif [[ $job == forecast ]]; then
          diff -u - calls <<'CASES'
ViewControl.ForecastViews
CASES
        elif [[ $job == mixed ]]; then
          diff -u - calls <<'CASES'
ViewControl.MixedFrames
CASES
        elif [[ $job == pressure ]]; then
          diff -u - calls <<'CASES'
ViewControl.PressureManyDraws
ViewControl.PressureOneMesh
CASES
        else
          diff -u - calls <<'CASES'
ViewControl.LegacyOverlayAfterOverlayFree
ViewControl.FourMoversWithFixedCameraAndCards
ViewControl.DeepColourAndOpeningPick
CASES
        fi
      else
        [[ $rc != 0 ]] || { echo "false pass: $mode"; exit 1; }
        if [[ $mode != other ]]; then [[ $(wc -l < calls) -eq 1 ]]; fi
      fi
    done
  done
done
# An unlocked invocation does not launch anything.
: > calls
for job in timing interval slope-time; do
  if mode=good PALLADION_MEASURE_LOCK_FILE= bash check.sh ./bin "out dir" "$job" >log 2>&1; then exit 1; fi
done
[[ ! -s calls ]]
# A live battery (or one still exiting) excludes a timing job.
: > calls
echo "$$" > "$tmp/palladion-gpu-battery-$(id -u).pid"
if mode=good bash check.sh ./bin "out dir" timing >log 2>&1; then exit 1; fi
[[ ! -s calls ]]
