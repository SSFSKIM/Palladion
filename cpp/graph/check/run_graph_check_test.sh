#!/usr/bin/env bash
# run_graph_check.sh's decisions, with stand-ins for run_battery.sh, tools/bootstrap and the graph-check binary (no GPU,
# no install). Each case would fail without the rule it names. The test's own environment may hold anything the gate
# exports (PALLADION_GATE_HOST=linux in its unit jobs, a leftover switch): every run starts from a cleared one.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
script="$here/run_graph_check.sh"
jobs="$here/../../../ci/jobs.d/n3.toml"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
n=0
fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { n=$((n + 1)); }

# The battery stand-in: a section per executor in STUB_SECTIONS ("metal:9 kosmickrisp:0"), each as run_battery.sh and
# gtest print it, after printing what it was handed.
cat > "$tmp/runner" <<'R'
#!/usr/bin/env bash
echo "handed executors=${PALLADION_BATTERY_EXECUTORS-unset} filter=${GTEST_FILTER-unset} novalidation=${PALLADION_GPU_NO_VALIDATION-unset} apionly=${PALLADION_GPU_API_VALIDATION_ONLY-unset} hang=${PALLADION_GPU_HANG_TESTS-unset} vkdriver=${VK_DRIVER_FILES-unset} lavapipe=${PALLADION_LAVAPIPE_ICD:+set}"
for s in ${STUB_SECTIONS:-}; do
  echo "== ${s%%:*} SOMEVAR=1"
  echo "[==========] Running ${s##*:} tests from 1 test suite."
done
exit "${STUB_RC:-0}"
R
cat > "$tmp/has" <<'R'
#!/usr/bin/env bash
echo "extra cpu-vulkan: mesa-vulkan-drivers 1"
R
cat > "$tmp/lacks" <<'R'
#!/usr/bin/env bash
echo "bootstrap: the extra 'cpu-vulkan' is not installed on this machine" >&2; exit 1
R
# The cost stand-in: prints its filter and validation, the lock's owner as it runs, and RUN lines for STUB_FAMILIES.
cat > "$tmp/cost" <<'R'
#!/usr/bin/env bash
echo "cost executor=$PALLADION_GPU_EXECUTOR novalidation=$PALLADION_GPU_NO_VALIDATION args=$* mtl=${MTL_DEBUG_LAYER-unset} lockowner=$(cat "$TMPDIR/palladion-gpu-battery-$(id -u).pid" 2>/dev/null) parent=$PPID"
for f in ${STUB_FAMILIES:-Sizes/GraphCost GraphCostWarm}; do echo "[ RUN      ] $f.X"; done
R
touch "$tmp/bin"
chmod +x "$tmp"/runner "$tmp"/has "$tmp"/lacks "$tmp"/cost "$tmp/bin"

# Every run starts from an environment with none of the variables the script reads or clears.
clean=(env -u PALLADION_GATE_HOST -u PALLADION_GRAPH_COST -u PALLADION_GPU_NO_VALIDATION -u PALLADION_GPU_API_VALIDATION_ONLY
       -u PALLADION_GPU_HANG_TESTS -u PALLADION_BATTERY_EXECUTORS -u PALLADION_LAVAPIPE_ICD -u GTEST_FILTER -u VK_DRIVER_FILES
       -u MTL_DEBUG_LAYER TMPDIR="$tmp" PLD_RUN_BATTERY="$tmp/runner" PLD_COST_RUNNER="$tmp/cost")
check() { "${clean[@]}" "$@" bash "$script" check "$tmp/bin" "$tmp/out" 2>&1; }
cost() { "${clean[@]}" "$@" bash "$script" cost "$tmp/bin" "$tmp/out" 2>&1; }

# 1. linux is not a host of graph-check until the lock defines the extra.
hosts="$(awk '/^name = "graph-check"/{f=1} f&&/^hosts/{print; exit}' "$jobs")"
[ "$hosts" = 'hosts = ["mac", "l4"]' ] || fail "graph-check's hosts: $hosts"; pass

# 2. The test's own environment holds the gate's role (its unit jobs on linux): an unset-role run still takes the
#    non-linux branch, since every run starts cleared.
export PALLADION_GATE_HOST=linux PALLADION_GRAPH_COST=1
o="$(STUB_SECTIONS="metal:9" check PLD_BOOTSTRAP="$tmp/lacks")" || fail "an unset role, with linux inherited by the test: $o"
[[ "$o" == *"executors=unset"* ]] || fail "an unset role took the linux branch: $o"; pass
unset PALLADION_GATE_HOST PALLADION_GRAPH_COST

# The role decides the executors and the extra.
o="$(STUB_SECTIONS="metal:9 kosmickrisp:9" check PALLADION_GATE_HOST=mac PLD_BOOTSTRAP="$tmp/lacks")" || fail "mac: $o"
[[ "$o" == *"executors=unset filter=GraphCheck.*"* ]] || fail "mac: $o"; pass
o="$(STUB_SECTIONS="vulkan:9" check PALLADION_GATE_HOST=l4 PLD_BOOTSTRAP="$tmp/lacks")" || fail "l4 without the extra: $o"; pass
o="$(STUB_SECTIONS="lavapipe:9" check PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/has")" || fail "linux with the extra: $o"
[[ "$o" == *"executors=lavapipe"*"lavapipe=set"* ]] || fail "linux: $o"; pass
if o="$(STUB_SECTIONS="lavapipe:9" check PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/lacks")"; then fail "linux without the extra passed: $o"; fi
[[ "$o" == *"cpu-vulkan"* && "$o" != *handed* ]] || fail "linux without the extra: $o"; pass

# 3. Inherited switches change nothing in check mode: no cost branch, validation and selection as the script sets them.
o="$(STUB_SECTIONS="vulkan:9" check PALLADION_GATE_HOST=l4 PALLADION_GRAPH_COST=1 PALLADION_GPU_NO_VALIDATION=1 \
     PALLADION_GPU_API_VALIDATION_ONLY=1 PALLADION_GPU_HANG_TESTS=1 GTEST_FILTER=Nothing.* VK_DRIVER_FILES=/x/lvp.json \
     PALLADION_BATTERY_EXECUTORS=lavapipe)" || fail "inherited switches: $o"
[[ "$o" == *"executors=unset filter=GraphCheck.* novalidation=unset apionly=unset hang=unset vkdriver=unset lavapipe="* \
   && "$o" != *"cost executor"* ]] || fail "inherited switches reached the run: $o"; pass
#    Zero tests on an executor that ran fails by name; so does a role's executor that did not run.
if o="$(STUB_SECTIONS="metal:9 kosmickrisp:0" check PALLADION_GATE_HOST=mac)"; then fail "zero tests passed: $o"; fi
[[ "$o" == *"executor kosmickrisp ran no test"* ]] || fail "zero tests: $o"; pass
if o="$(STUB_SECTIONS="metal:9" check PALLADION_GATE_HOST=mac)"; then fail "a missing executor passed: $o"; fi
[[ "$o" == *"executor kosmickrisp did not run"* ]] || fail "a missing executor: $o"; pass
if o="$(STUB_SECTIONS="" check PALLADION_GATE_HOST=l4)"; then fail "no executor passed: $o"; fi; pass
#    The mode is an argument.
if o="$("${clean[@]}" bash "$script" "$tmp/bin" "$tmp/out" 2>&1)"; then fail "no mode passed: $o"; fi; pass

# 4. The cost filter names the parameterised family and the warm case, and a family that ran nothing fails.
o="$(cost PALLADION_GATE_HOST=mac)" || fail "cost: $o"
[[ "$o" == *"novalidation=1 args=--gtest_filter=Sizes/GraphCost.*:GraphCostWarm.* mtl=unset"* ]] || fail "cost filter: $o"; pass
if o="$(STUB_FAMILIES=GraphCostWarm cost PALLADION_GATE_HOST=mac)"; then fail "a cost family that ran nothing passed: $o"; fi
[[ "$o" == *"family Sizes/GraphCost ran no test"* ]] || fail "an empty family: $o"; pass
if o="$(cost PALLADION_GATE_HOST=linux)"; then fail "a cost run on linux passed: $o"; fi; pass

# 5. The lock: held by the script before the binary starts, refused behind a live owner, taken over from a dead one,
#    released only by its owner.
lock="$tmp/palladion-gpu-battery-$(id -u).pid"
o="$(cost)" || fail "cost: $o"
[[ "$o" =~ lockowner=[0-9]+ ]] || fail "the lock was not held while the binary ran: $o"
[ ! -e "$lock" ] || fail "the owner did not release the lock"; pass
sleep 30 & live=$!
echo "$live" > "$lock"
if o="$(cost)"; then fail "a cost run behind a live lock started: $o"; fi
[[ "$o" == *"(pid $live) holds the GPU"* && "$o" != *"cost executor"* ]] || fail "a live lock: $o"
[ "$(cat "$lock")" = "$live" ] || fail "a refused run touched the live lock"; pass
kill "$live"; wait "$live" 2>/dev/null || true
o="$(cost)" || fail "a dead owner's lock was not taken over: $o"
[ ! -e "$lock" ] || fail "a taken-over lock was not released"; pass
cat > "$tmp/thief" <<'R'
#!/usr/bin/env bash
echo 1 > "$TMPDIR/palladion-gpu-battery-$(id -u).pid"
echo "[ RUN      ] Sizes/GraphCost.X"; echo "[ RUN      ] GraphCostWarm.X"
R
chmod +x "$tmp/thief"
o="$(cost PLD_COST_RUNNER="$tmp/thief")" || fail "thief: $o"
[ "$(cat "$lock")" = 1 ] || fail "a lock another owner holds was released"; pass
rm -f "$lock"

# 6. The script's own lines name no path and no environment value.
o="$("${clean[@]}" bash "$script" check "$tmp/nothing" "$tmp/out" 2>&1 || true)"
[[ "$o" != *"$tmp"* ]] || fail "a line named a path: $o"; pass
o="$(STUB_SECTIONS="metal:9" check PALLADION_GATE_HOST=mac 2>&1 || true)"
grep '^run_graph_check.sh' <<<"$o" | grep -q '/' && fail "a line named a path: $o"; pass

echo "run_graph_check.sh: $n cases pass"
