#!/usr/bin/env bash
set -euo pipefail
[[ ${PALLADION_GATE_HOST-} == mac ]] || { echo "Metal gate host expected" >&2; exit 2; }
for name in $(compgen -e); do
  case "$name" in GTEST_*|MTL_*) unset "$name" ;; esac
done
export PALLADION_REQUIRE_GPU=1
# Validation is process-wide. Also capture the uninstrumented shader results
# before taking the first cost row; a validation-only match is not identity.
MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert \
  "$1" --gtest_filter=ViewCompareMetal.Validate --gtest_fail_if_no_test_selected
tools/measure --quiet-gpu "$1" --gtest_filter=ViewCompareMetal.Measure --gtest_fail_if_no_test_selected
