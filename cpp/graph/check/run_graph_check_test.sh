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

# The binary stand-in lists nine GraphCheck tests and opens nothing.
cat > "$tmp/bin" <<'R'
#!/usr/bin/env bash
[ "${1-}" = --gtest_list_tests ] || { echo "the binary ran outside the battery: $*" >&2; exit 3; }
echo "GraphCheck."
for t in A B C D E F G H I; do echo "  $t"; done
exit "${STUB_LIST_RC:-0}"
R
# The battery stand-in: a section per executor in STUB_SECTIONS ("metal:9:9", executor:completed:passed), each as
# run_battery.sh and gtest print it, after a line of what it was handed (vk: the names of every VK_* variable it got). Under sharding (GTEST_TOTAL_SHARDS) a section
# completes a third of its tests, as gtest would. Headers and lines carry an absolute path and assignments.
cat > "$tmp/runner" <<'R'
#!/usr/bin/env bash
echo "handed executors=${PALLADION_BATTERY_EXECUTORS-unset} filter=${GTEST_FILTER-unset} novalidation=${PALLADION_GPU_NO_VALIDATION-unset} apionly=${PALLADION_GPU_API_VALIDATION_ONLY-unset} hang=${PALLADION_GPU_HANG_TESTS-unset} vkdriver=${VK_DRIVER_FILES-unset} lavapipe=${PALLADION_LAVAPIPE_ICD-unset} lvplib=${PALLADION_LAVAPIPE_LIBRARY_PATH-unset} gtest=$(compgen -e | grep '^GTEST_' | grep -v '^GTEST_FILTER$' | tr '\n' ,) vk=$(compgen -e | grep '^VK_' | sort | tr '\n' ,) addlayer=${VK_ADD_LAYER_PATH-unset}"
for s in ${STUB_SECTIONS:-}; do
  IFS=: read -r e c p <<<"$s"
  [ -n "${GTEST_TOTAL_SHARDS-}" ] && { c=$((c / 3)); p=$((p / 3)); }
  case "$e" in
    metal) echo "== metal MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 PALLADION_GPU_ARTIFACTS=/SENTINEL-PATH/user-name/out/metal" ;;
    *) echo "== $e VK_DRIVER_FILES=/SENTINEL-PATH/user-name/icd.json PALLADION_GPU_EXECUTOR=$e" ;;
  esac
  echo "[==========] Running $c tests from 1 test suite."
  echo "/SENTINEL-PATH/user-name/cpp/graph/check/graph_check.cpp:40: Failure (a stand-in line) HOME=/SENTINEL-PATH/user-name"
  [ "$c" != none ] && echo "[==========] $c tests from 1 test suite ran. (5 ms total)"
  echo "[  PASSED  ] $p tests."
  [ "$p" != "$c" ] && echo "[  SKIPPED ] $((c - p)) tests, listed below:"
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
chmod +x "$tmp"/runner "$tmp"/has "$tmp"/lacks "$tmp/bin"

# Every run starts from an environment with none of the variables the script reads or clears.
clean=(env -u PALLADION_GATE_HOST -u PALLADION_GRAPH_COST -u PALLADION_GPU_NO_VALIDATION -u PALLADION_GPU_API_VALIDATION_ONLY
       -u PALLADION_GPU_HANG_TESTS -u PALLADION_BATTERY_EXECUTORS -u PALLADION_LAVAPIPE_ICD -u VK_DRIVER_FILES
       -u MTL_DEBUG_LAYER)
for v in $(compgen -e); do case "$v" in GTEST_*|VK_*) clean+=(-u "$v") ;; esac; done
clean+=(PLD_RUN_BATTERY="$tmp/runner")  # after every -u: env reads the first assignment's end as its options' end
check() { rm -rf "$tmp/out"; "${clean[@]}" "$@" bash "$script" check "$tmp/bin" "$tmp/out" 2>&1; }

# 1. graph-check is N3's only job, and linux is not one of its hosts until the lock defines the extra.
[ "$(grep -c '^name = ' "$jobs")" = 1 ] && grep -q '^name = "graph-check"' "$jobs" || fail "n3.toml's jobs"
hosts="$(awk '/^name = "graph-check"/{f=1} f&&/^hosts/{print; exit}' "$jobs")"
[ "$hosts" = 'hosts = ["mac", "l4"]' ] || fail "graph-check's hosts: $hosts"; pass

# 2. The test's own environment holds the gate's role (its unit jobs on linux): an unset-role run still takes the
#    non-linux branch, since every run starts cleared.
export PALLADION_GATE_HOST=linux
o="$(STUB_SECTIONS="metal:9:9" check PLD_BOOTSTRAP="$tmp/lacks")" || fail "an unset role, with linux inherited by the test: $o"
[[ "$o" == *"executors=unset"* ]] || fail "an unset role took the linux branch: $o"; pass
unset PALLADION_GATE_HOST

# 3. The role decides the executors and the extra.
o="$(STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac PLD_BOOTSTRAP="$tmp/lacks")" || fail "mac: $o"
[[ "$o" == *"executors=unset filter=GraphCheck.*"* ]] || fail "mac: $o"; pass
o="$(STUB_SECTIONS="vulkan:9:9" check PALLADION_GATE_HOST=l4 PLD_BOOTSTRAP="$tmp/lacks")" || fail "l4 without the extra: $o"; pass
#    linux takes lavapipe's manifest (and its library path) from the install's environment, at whatever path it names,
#    and fails by name where it is absent or names no file. (Relative here, so the filter shows it.)
mkdir -p "$tmp/prefix/share/vulkan/icd.d"; : > "$tmp/prefix/share/vulkan/icd.d/lvp_icd.x86_64.json"
icd=prefix/share/vulkan/icd.d/lvp_icd.x86_64.json
o="$(cd "$tmp" && STUB_SECTIONS="lavapipe:9:9" check PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/has" \
     PALLADION_LAVAPIPE_ICD="$icd" PALLADION_LAVAPIPE_LIBRARY_PATH=prefix/lib)" || fail "linux with the extra: $o"
[[ "$o" == *"executors=lavapipe"*"lavapipe=$icd lvplib=prefix/lib "* ]] || fail "linux: $o"; pass
if o="$(STUB_SECTIONS="lavapipe:9:9" check PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/has")"; then
  fail "linux without a manifest passed: $o"; fi
[[ "$o" == *"PALLADION_LAVAPIPE_ICD is not set"* && "$o" != *handed* ]] || fail "linux without a manifest: $o"; pass
if o="$(cd "$tmp" && STUB_SECTIONS="lavapipe:9:9" check PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/has" \
        PALLADION_LAVAPIPE_ICD=prefix/missing.json)"; then fail "linux with a missing manifest passed: $o"; fi
[[ "$o" == *"PALLADION_LAVAPIPE_ICD names no file"* && "$o" != *handed* ]] || fail "linux with a missing manifest: $o"; pass
if o="$(STUB_SECTIONS="lavapipe:9:9" check PALLADION_GATE_HOST=linux PLD_BOOTSTRAP="$tmp/lacks")"; then fail "linux without the extra passed: $o"; fi
[[ "$o" == *"cpu-vulkan"* && "$o" != *handed* ]] || fail "linux without the extra: $o"; pass

# 4. Inherited switches change nothing: validation, selection, every GTEST_* variable and every Vulkan variable but the
#    layer search paths are as the script sets them. The validation layer's settings in all their environment forms
#    (VK_KHRONOS_VALIDATION_<x>, VK_VALIDATION_<x>, bare VK_<x>, the deprecated VK_LAYER_<x>) and its settings file's
#    path are cleared; the install's layer search path is kept.
o="$(STUB_SECTIONS="vulkan:9:9" check PALLADION_GATE_HOST=l4 PALLADION_GRAPH_COST=1 PALLADION_GPU_NO_VALIDATION=1 \
     PALLADION_GPU_API_VALIDATION_ONLY=1 PALLADION_GPU_HANG_TESTS=1 GTEST_FILTER=Nothing.* VK_DRIVER_FILES=/x/lvp.json \
     PALLADION_BATTERY_EXECUTORS=lavapipe GTEST_REPEAT=3 GTEST_SHUFFLE=1 GTEST_ALSO_RUN_DISABLED_TESTS=1 \
     GTEST_BREAK_ON_FAILURE=1 GTEST_FAIL_FAST=1 GTEST_OUTPUT=xml:/x/o.xml GTEST_SHARD_INDEX=0 \
     PALLADION_LAVAPIPE_ICD=/x/lvp.json PALLADION_LAVAPIPE_LIBRARY_PATH=/x/lib \
     VK_LAYER_DISABLES=VK_VALIDATION_FEATURE_DISABLE_ALL_EXT VK_KHRONOS_VALIDATION_VALIDATE_CORE=false \
     VK_VALIDATION_DISABLES=VK_VALIDATION_FEATURE_DISABLE_ALL_EXT VK_DISABLES=VK_VALIDATION_FEATURE_DISABLE_ALL_EXT \
     VK_LAYER_SETTINGS_PATH=/x/vk_layer_settings.txt VK_ADD_LAYER_PATH=layers.d)" || fail "inherited switches: $o"
[[ "$o" == *"executors=unset filter=GraphCheck.* novalidation=unset apionly=unset hang=unset vkdriver=unset lavapipe=unset lvplib=unset gtest= vk=VK_ADD_LAYER_PATH, addlayer=layers.d"$'\n'* ]] \
  || fail "inherited switches reached the run: $o"; pass
#    A partial run fails by name: inherited sharding is cleared (the stand-in shards when it sees it), and a run that
#    completes fewer than the binary lists fails.
o="$(STUB_SECTIONS="vulkan:9:9" check PALLADION_GATE_HOST=l4 GTEST_TOTAL_SHARDS=3 GTEST_SHARD_INDEX=0)" \
  || fail "inherited sharding reached the run: $o"; pass
if o="$(STUB_SECTIONS="metal:9:9 kosmickrisp:3:3" check PALLADION_GATE_HOST=mac)"; then fail "a partial run passed: $o"; fi
[[ "$o" == *"executor kosmickrisp completed 3 and passed 3 of the 9 GraphCheck tests"* ]] || fail "a partial run: $o"; pass
#    A run announced but never completed (a crash after "Running") fails by name.
if o="$(STUB_SECTIONS="vulkan:none:0" check PALLADION_GATE_HOST=l4)"; then fail "an uncompleted run passed: $o"; fi
[[ "$o" == *"executor vulkan completed none and passed 0 of the 9"* ]] || fail "an uncompleted run: $o"; pass
#    A skip fails: no GraphCheck case has a skip reason the script recognises.
if o="$(STUB_SECTIONS="vulkan:9:8" check PALLADION_GATE_HOST=l4)"; then fail "a skip passed: $o"; fi
[[ "$o" == *"executor vulkan completed 9 and passed 8 of the 9"* ]] || fail "a skip: $o"; pass
#    A role's executor that did not run fails by name, and so does a run where none did.
if o="$(STUB_SECTIONS="metal:9:9" check PALLADION_GATE_HOST=mac)"; then fail "a missing executor passed: $o"; fi
[[ "$o" == *"executor kosmickrisp did not run"* ]] || fail "a missing executor: $o"; pass
#    (No role, so no executor is required: the run where none ran fails on that alone.)
if o="$(STUB_SECTIONS="" check)"; then fail "no executor passed: $o"; fi
[[ "$o" == *"no executor ran"* ]] || fail "no executor: $o"; pass
#    The battery's own failure fails the script.
if o="$(STUB_SECTIONS="vulkan:9:9" STUB_RC=1 check PALLADION_GATE_HOST=l4)"; then fail "the battery's failure passed: $o"; fi; pass
#    A binary that lists nothing fails before any run.
printf '#!/usr/bin/env bash\n' > "$tmp/empty"; chmod +x "$tmp/empty"
if o="$("${clean[@]}" bash "$script" check "$tmp/empty" "$tmp/out" 2>&1)"; then fail "an empty listing passed: $o"; fi
[[ "$o" == *"lists no GraphCheck test"* && "$o" != *handed* ]] || fail "an empty listing: $o"; pass
#    A listing that prints its tests and then fails is no count: the script fails before any run.
if o="$(STUB_LIST_RC=1 STUB_SECTIONS="vulkan:9:9" check PALLADION_GATE_HOST=l4)"; then fail "a failed listing passed: $o"; fi
[[ "$o" == *"the binary's test listing failed"* && "$o" != *handed* ]] || fail "a failed listing: $o"; pass

# 5. The mode is an argument, and only check exists.
if o="$("${clean[@]}" bash "$script" "$tmp/bin" "$tmp/out" 2>&1)"; then fail "no mode passed: $o"; fi; pass
if o="$("${clean[@]}" bash "$script" cost "$tmp/bin" "$tmp/out" 2>&1)"; then fail "cost mode passed: $o"; fi; pass

# 6. No absolute path and no NAME=value passes into what is printed or written, in passing and failing runs; each
#    executor's header becomes its name and its validation mode.
o="$(STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac)" || fail "mac with sentinels: $o"
log="$(cat "$tmp/out/graph-check.log")"
[[ "$o" != *SENTINEL* && "$log" != *SENTINEL* && "$o" != *"$tmp"* && "$log" != *"$tmp"* ]] || fail "a path passed: $o"
! grep -Eq '[A-Z][A-Z0-9_]+=' <<<"$o$log" || fail "an assignment passed: $o"
[[ "$o" == *"== metal (Metal debug layer and shader validation)"* && "$o" == *"== kosmickrisp (Khronos validation)"* ]] \
  || fail "the headers: $o"; pass
if o="$(STUB_SECTIONS="vulkan:9:4" check PALLADION_GATE_HOST=l4)"; then fail "a failing run passed: $o"; fi
log="$(cat "$tmp/out/graph-check.log")"
[[ "$o" != *SENTINEL* && "$log" != *SENTINEL* && "$o" != *"$tmp"* ]] || fail "a path passed in a failing run: $o"
! grep -Eq '[A-Z][A-Z0-9_]+=' <<<"$o$log" || fail "an assignment passed in a failing run: $o"; pass
o="$("${clean[@]}" bash "$script" check "$tmp/nothing" "$tmp/out" 2>&1 || true)"
[[ "$o" != *"$tmp"* ]] || fail "a line named a path: $o"; pass

echo "run_graph_check.sh: $n cases pass"
