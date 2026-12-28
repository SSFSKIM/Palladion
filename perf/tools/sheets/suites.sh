#!/bin/bash
# suites.sh FILTER SUITE...: in the tree, of the programs in run/
export PALLADION_WARM_THREADS=${WT:-4} PLD_SHADERC=$PWD/run/pld-shaderc; f=$1; shift; mkdir -p log
for s in "$@"; do echo "== $s $(date -u +%T)"; tools/env run/$s --gtest_filter="$f" > log/$s.log 2>&1; grep "FAILED\|tests from\|PASSED\|\[sky\] behind\|sheet\|paper\|Failure" log/$s.log | tail -25 | cut -c1-250; done; date -u +%T
