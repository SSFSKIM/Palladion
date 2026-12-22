#!/usr/bin/env bash
# Each native job has a fixed list of required cases. Neither a skip nor a pass from a
# different executor is evidence, and no GPU work follows a failed first case.
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$(dirname "$0")/../check.sh" "$tmp/check.sh"
mkdir -p "$tmp/cpp/gpu/testkit" "$tmp/tools"
cd "$tmp"
export TMPDIR="$tmp"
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
cat > stub <<'STUB'
#!/usr/bin/env bash
set -eu
if [[ $# -gt 0 ]]; then
  [[ "$PALLADION_GPU_EXECUTOR" == "$expected" && "$PALLADION_REQUIRE_GPU" == 1 ]]
  [[ "$PALLADION_GPU_NO_VALIDATION" == 1 && "$PALLADION_VIEW_TIMING" == 1 ]]
  [[ -z ${MTL_DEBUG_LAYER-}${MTL_SHADER_VALIDATION-}${VK_DRIVER_FILES-}${GTEST_TOTAL_SHARDS-} ]]
  [[ "$1" == "--gtest_filter=$timing" ]]
  GTEST_FILTER=$timing
  echo "$GTEST_FILTER" >> calls
fi
if [[ $mode == fail ]]; then exit 1; fi
if [[ $mode == skip ]]; then echo "[  SKIPPED ] $GTEST_FILTER"; exit 0; fi
if [[ $mode == other ]]; then echo "[       OK ] ViewControl.Other"; exit 0; fi
echo "[       OK ] $GTEST_FILTER (3 ms)"
STUB
cat > tools/measure <<'STUB'
#!/usr/bin/env bash
set -eu
[[ $1 == --quiet-gpu ]]
shift
exec "$@"
STUB
cat > bin <<'STUB'
#!/usr/bin/env bash
set -eu
if [[ $1 == --gtest_filter=*Timing.* ]]; then exec ./stub "$@"; fi
[[ $PALLADION_GPU_EXECUTOR == "$expected" && $PALLADION_GPU_NO_VALIDATION == 1 && $PALLADION_VIEW_TIMING == 1 ]]
[[ -z ${MTL_DEBUG_LAYER-}${MTL_SHADER_VALIDATION-}${VK_DRIVER_FILES-}${GTEST_TOTAL_SHARDS-} ]]
case $1 in
  --gtest_filter=ViewCost.ParallelTail|--gtest_filter=ViewCost.CardCost) test=${1#--gtest_filter=} ;;
  *) exit 1 ;;
esac
echo "$test" >> calls
echo "[       OK ] $test (4 ms)"
STUB
chmod +x cpp/gpu/testkit/run_battery.sh stub tools/measure bin
export PALLADION_GPU_NO_VALIDATION=1 PALLADION_GPU_FRAME_CHURN=1 PALLADION_GPU_PIPELINED_RATE=1 GTEST_TOTAL_SHARDS=2
export expected mode timing PALLADION_GATE_HOST
for PALLADION_GATE_HOST in l4 mac; do
  expected=vulkan
  if [[ $PALLADION_GATE_HOST == mac ]]; then expected=metal; fi
  for job in pixels cycle learn forecast capacity policy requested colour cards card-cost regions regions-time breakdown breakdown-time foldgroup foldgroup-time tail; do
    timing=ViewTiming.LargeColour
    if [[ $job == breakdown-time ]]; then timing=ViewTiming.Breakdown; fi
    if [[ $job == foldgroup-time ]]; then timing=FoldGroupTiming.Passes; fi
    for mode in good fail skip other; do
      : > calls
      rc=0
      bash check.sh ./bin "out dir" "$job" >log 2>&1 || rc=$?
      if [[ $mode == good ]]; then
        [[ $rc == 0 ]] || { cat log; exit 1; }
        if [[ $job == card-cost ]]; then
          diff -u - calls <<'CASES'
ViewControl.CardCost
ViewCost.CardCost
CASES
        elif [[ $job == cards ]]; then
          diff -u - calls <<'CASES'
ViewControl.CardCost
CASES
        elif [[ $job == learn ]]; then
          diff -u - calls <<'CASES'
ViewControl.LearnedViews
CASES
        elif [[ $job == cycle ]]; then
          diff -u - calls <<'CASES'
ViewControl.RecycledViews
CASES
        elif [[ $job == foldgroup-time ]]; then
          diff -u - calls <<'CASES'
FoldGroupTiming.Passes
CASES
        elif [[ $job == foldgroup ]]; then
          diff -u - calls <<'CASES'
FoldGroup.Validated
CASES
        elif [[ $job == breakdown-time ]]; then
          diff -u - calls <<'CASES'
ViewTiming.Breakdown
CASES
        elif [[ $job == breakdown ]]; then
          diff -u - calls <<'CASES'
ViewControl.Breakdown
CASES
        elif [[ $job == regions-time ]]; then
          diff -u - calls <<'CASES'
ViewTiming.LargeColour
CASES
        elif [[ $job == regions ]]; then
          diff -u - calls <<'CASES'
ViewControl.ViewRegions
ViewControl.LargeColour
ViewControl.RegionPairs
CASES
        elif [[ $job == tail ]]; then
          diff -u - calls <<'CASES'
ViewControl.ParallelTail
ViewControl.ParallelTailLarge
ViewCost.ParallelTail
CASES
        elif [[ $job == colour ]]; then
          diff -u - calls <<'CASES'
ViewControl.LargeColour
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
        else
          diff -u - calls <<'CASES'
ViewControl.LegacyOverlayAfterOverlayFree
ViewControl.FourMoversWithFixedCameraAndCards
ViewControl.DeepColourAndOpeningPick
ViewControl.Opacity
CASES
        fi
      else
        [[ $rc != 0 ]] || { echo "false pass: $mode"; exit 1; }
        if [[ $mode != other ]]; then [[ $(wc -l < calls) -eq 1 ]]; fi
      fi
    done
  done
done
