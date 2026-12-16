#!/usr/bin/env bash
# Run from the checkout root, inside tools/env. The battery owns the device process and watchdog.
set -euo pipefail
bin=${1:?missing motion binary}
out=${2:?missing artifact directory}
case "${PALLADION_GATE_HOST-}" in
  mac) executors=metal,kosmickrisp ;;
  l4) executors=vulkan ;;
  linux)
    [[ -f ${PALLADION_LAVAPIPE_ICD-} ]] || { echo 'n4-motion: missing lavapipe manifest' >&2; exit 1; }
    executors=lavapipe ;;
  *) echo 'n4-motion: expected the mac, l4 or linux host' >&2; exit 2 ;;
esac
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY \
  PALLADION_GPU_HANG_TESTS PALLADION_GPU_COST MTL_SHADER_VALIDATION MTL_DEBUG_LAYER MTL_DEBUG_LAYER_ERROR_MODE
for name in $(compgen -e); do
  case "$name" in
    VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$name" ;;
  esac
done
export PALLADION_BATTERY_EXECUTORS="$executors" GTEST_FILTER='RegionsGpu.*'
listing=$("$bin" --gtest_list_tests 2>/dev/null) || { echo 'n4-motion: cannot list tests' >&2; exit 1; }
tests=$(awk '/^RegionsGpu\.[[:space:]]*$/ { suite=1; next } /^[^ ]/ { suite=0 } suite && /^  / { print "RegionsGpu." $1 }' <<<"$listing" | paste -sd, -)
[[ -n $tests ]] || { echo 'n4-motion: no tests listed' >&2; exit 1; }
# A stale binary can pass every discovered test while omitting a required witness.
for required in RegionsGpu.OrderedLocalCompositeMatchesEveryDisplayWordAndId \
                RegionsGpu.ClusteredSubmissionPreservesColourAndOriginalIds \
                RegionsGpu.OutputCallerMatchesStandaloneAtEveryPixel; do
  [[ ,$tests, == *",$required,"* ]] || { echo "n4-motion: missing $required in test listing" >&2; exit 1; }
done
mkdir -p "$out"
cpp/gpu/testkit/run_battery.sh "$bin" "$out" 2>&1 | awk -v hosts="$executors" -v cases="$tests" '
  BEGIN { n=split(hosts,host,","); m=split(cases,test,",") }
  /^== / { ex=$2; ran[ex]++; print "== " ex " (validated)"; next }
  /^\[ +OK +\]/ { ok[ex,$4]++ }
  /^\[==========\].* ran\./ { done[ex]++ }
  {
    gsub(/[a-zA-Z_][a-zA-Z0-9_]*=[^ ]*/, "<assignment>")
    gsub(/\/[^[:space:]]+/, "<path>")
    print
  }
  END {
    for (i=1;i<=n;i++) {
      e=host[i]
      if (ran[e]!=1 || done[e]!=1) {print "n4-motion: " e " did not complete once"; bad=1}
      for (j=1;j<=m;j++) if (ok[e,test[j]]!=1) {
        print "n4-motion: " e " did not pass " test[j] " once"; bad=1
      }
    }
    if (bad) exit 1
  }' | tee "$out/n4-motion.log"
