#!/usr/bin/env bash
# run_graph_check.sh's choice of executors and its one condition on the cpu-vulkan extra, with stand-ins for
# run_battery.sh and tools/bootstrap (no GPU, no install): a run for linux requires the extra and runs lavapipe alone;
# a run for any other host never reads the extra.
set -euo pipefail
script="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)/run_graph_check.sh"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/runner" <<'R'
#!/usr/bin/env bash
echo "runner executors=${PALLADION_BATTERY_EXECUTORS-unset} filter=$GTEST_FILTER icd=${PALLADION_LAVAPIPE_ICD-unset}"
R
cat > "$tmp/has" <<'R'
#!/usr/bin/env bash
echo "extra cpu-vulkan: mesa-vulkan-drivers 1"
R
cat > "$tmp/lacks" <<'R'
#!/usr/bin/env bash
echo "bootstrap: the extra 'cpu-vulkan' is not installed on this machine" >&2; exit 1
R
chmod +x "$tmp"/*
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { env -u PALLADION_BATTERY_EXECUTORS -u PALLADION_LAVAPIPE_ICD -u GTEST_FILTER PLD_RUN_BATTERY="$tmp/runner" "$@" "$script" bin out 2>&1; }

o="$(run PALLADION_GATE_HOST=mac PLD_BOOTSTRAP="$tmp/lacks")" || fail "mac without the extra failed: $o"
[[ "$o" == *"executors=unset filter=GraphCheck.*"* ]] || fail "mac: $o"
o="$(run PALLADION_GATE_HOST=l4 PLD_BOOTSTRAP="$tmp/lacks")" || fail "l4 without the extra failed: $o"
[[ "$o" == *"executors=unset"* ]] || fail "l4: $o"
o="$(run PLD_BOOTSTRAP="$tmp/lacks")" || fail "a run by hand without the extra failed: $o"
o="$(run PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/has")" || fail "linux with the extra failed: $o"
[[ "$o" == *"executors=lavapipe filter=GraphCheck.* icd=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json"* ]] || fail "linux: $o"
if o="$(run PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/lacks")"; then fail "linux without the extra passed: $o"; fi
[[ "$o" == *"cpu-vulkan"* && "$o" != *runner* ]] || fail "linux without the extra: $o"
o="$(run PALLADION_GATE_HOST=mac PALLADION_GRAPH_COST=1 PLD_BOOTSTRAP="$tmp/lacks")" || fail "cost: $o"
[[ "$o" == *"filter=GraphCost.*"* ]] || fail "cost: $o"
echo "run_graph_check.sh: 7 cases pass"
