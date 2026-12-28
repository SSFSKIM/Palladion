A=$PWD/n3-uneven-gpu; mkdir -p $A; set -o pipefail
S='^\[ +(OK|FAILED|PASSED|SKIPPED) |^== |Failure|^\{"arm"|which|differs'
PALLADION_GATE_HOST=l4 cpp/graph/check/run_graph_check.sh check build/release/bin/graph-check $A 2>&1 | grep --line-buffered -E "$S" | cut -c1-300; a=${PIPESTATUS[0]}; echo graph-check exit $a
cpp/gpu/testkit/run_battery.sh $PWD/build/release/bin/pld-n5-compose $A/n5 2>&1 | grep --line-buffered -E "$S" -A3 | cut -c1-300; b=${PIPESTATUS[0]}; echo n5-compose exit $b; exit $((a+b))
