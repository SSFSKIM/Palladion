#!/usr/bin/env bash
# Each native job has two required cases. Neither a skip nor a pass from a
# different executor is evidence, and no GPU work follows a failed first case.
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$(dirname "$0")/../check.sh" "$tmp/check.sh"
mkdir -p "$tmp/cpp/gpu/testkit"
cd "$tmp"
cat > cpp/gpu/testkit/run_battery.sh <<'STUB'
#!/usr/bin/env bash
set -eu
echo "$GTEST_FILTER" >> calls
[[ "$PALLADION_BATTERY_EXECUTORS" == "$expected" && "$2" == "out dir/$GTEST_FILTER" ]]
[[ -z ${PALLADION_GPU_NO_VALIDATION-}${PALLADION_GPU_FRAME_CHURN-}${PALLADION_GPU_PIPELINED_RATE-}${GTEST_TOTAL_SHARDS-} ]]
echo "== $expected"
if [[ $mode == fail ]]; then exit 1; fi
if [[ $mode == skip ]]; then echo "[  SKIPPED ] $GTEST_FILTER"; exit 0; fi
if [[ $mode == other && ( $GTEST_FILTER == *FourMovers* || $GTEST_FILTER == *PressureOneMesh ) ]]; then echo "[       OK ] ViewControl.Other"; exit 0; fi
echo "[       OK ] $GTEST_FILTER (3 ms)"
STUB
chmod +x cpp/gpu/testkit/run_battery.sh
export PALLADION_GPU_NO_VALIDATION=1 PALLADION_GPU_FRAME_CHURN=1 PALLADION_GPU_PIPELINED_RATE=1 GTEST_TOTAL_SHARDS=2
export expected mode PALLADION_GATE_HOST
for PALLADION_GATE_HOST in l4 mac; do
  expected=vulkan
  if [[ $PALLADION_GATE_HOST == mac ]]; then expected=metal; fi
  for job in pixels pressure; do
    for mode in good fail skip other; do
      : > calls
      rc=0
      bash check.sh bin "out dir" "$job" >log 2>&1 || rc=$?
      if [[ $mode == good ]]; then
        [[ $rc == 0 ]] || { cat log; exit 1; }
        if [[ $job == pressure ]]; then
          diff -u - calls <<'CASES'
ViewControl.PressureManyDraws
ViewControl.PressureOneMesh
CASES
        else
          diff -u - calls <<'CASES'
ViewControl.LegacyOverlayAfterOverlayFree
ViewControl.FourMoversWithFixedCameraAndCards
CASES
        fi
      else
        [[ $rc != 0 ]] || { echo "false pass: $mode"; exit 1; }
        if [[ $mode != other ]]; then [[ $(wc -l < calls) -eq 1 ]]; fi
      fi
    done
  done
done
