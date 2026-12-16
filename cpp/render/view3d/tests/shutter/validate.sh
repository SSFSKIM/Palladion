#!/usr/bin/env bash
# Only after a named L4 validation booking. Not a timing run.
set -euo pipefail
[[ ${1-} == booked-l4 && ${PALLADION_GATE_HOST-} == l4 && $(uname -s) == Linux ]] || {
    echo 'requires booked-l4 on the named L4 validation host' >&2; exit 2;
}
unset PALLADION_GPU_HANG_TESTS PALLADION_GPU_FRAME_CHURN PALLADION_GPU_PIPELINED_RATE \
    PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_COST \
    PALLADION_GPU_MUTATIONS PALLADION_GPU_EXECUTOR
for name in $(compgen -e); do
    case "$name" in
        VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
        GTEST_*|VK_*) unset "$name" ;;
    esac
done
export PALLADION_RUNTIME_DIR="$PWD/runtime-580aaa8a"
export PALLADION_BATTERY_EXECUTORS=vulkan PALLADION_SHUTTER_VALIDATION=booked-l4
export GTEST_FILTER=Shutter.DISABLED_Device
tools/env timeout --foreground 120s bash cpp/gpu/testkit/run_battery.sh "$PALLADION_RUNTIME_DIR/build/bin/pld-shutter-trial" \
    "$PALLADION_RUNTIME_DIR/validation" --gtest_also_run_disabled_tests \
    --gtest_repeat=1 --gtest_fail_if_no_test_selected |
awk '/^== / {runs++; executor=$2}
     /^\[ +OK +\]/ && $4=="Shutter.DISABLED_Device" && executor=="vulkan" {ok++}
     {print}
     END {if(runs!=1 || ok!=1) exit 1}'
