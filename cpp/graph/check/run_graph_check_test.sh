#!/usr/bin/env bash
# run_graph_check.sh's decisions, with stand-ins for run_battery.sh, tools/bootstrap and the graph-check binary (no GPU,
# no install). Each case would fail without the rule it names. The test's own environment may hold anything the gate
# exports (PALLADION_GATE_HOST=linux in its unit jobs, a leftover switch): every run starts from a cleared one.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
script="$here/run_graph_check.sh"
jobs="$here/../../../ci/jobs.d/n3.toml"
tmp="$(mktemp -d)"
. "$here/gpu_quiet.sh"
trap 'rm -rf "$tmp"' EXIT
n=0
fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { n=$((n + 1)); }

# The binary stand-in. Listing (no device): nine GraphCheck tests, or for a cost filter the cost tests it matches
# (gtest's patterns as globs), by family: Sizes/GraphCost (twelve), GraphCostWarm (one; STUB_LIST=nowarm drops it),
# GraphCostWarmCache (one), Threads/GraphCostWarmThreads (three, one per thread count), GraphCostMemory (three;
# STUB_LIST=nomemory drops them), Sizes/GraphCostRuns (two; STUB_LIST=noruns drops them) and case (f)'s judge,
# GraphCost.TimestampsAgainstEstimates (one; STUB_LIST=nojudge drops it). A cost run: a line of what it
# was handed (its filter, the switches, the cache directories by name and the files the layer's held when it started)
# and whether it holds the cost lock and is the process the battery's pid file names; then it plays the caches (a file
# in the layer's directory when it names one; one in the driver's when its switch is on, or always under
# STUB_DRIVER=ignores) and prints gtest's lines for the tests its filter matches, as STUB_COST asks: ok, skipall, skipone
# (Sizes/GraphCost.C/1 skipped), linger (a child left running, its pid added to $TMPDIR/linger), steal (the pid file
# rewritten to STUB_THIEF, a live process), sigterm and sigkill (the process kills itself after its first lines); STUB_SKIP_FILTER skips
# every test of the launch whose filter it equals. Each warming test prints its digest line (0123456789abcdef; another
# for the launch whose filter is STUB_DIGEST_FILTER; none for the launch whose filter is STUB_NODIGEST_FILTER, or for
# any under STUB_DIGEST=none).
cat > "$tmp/bin" <<'R'
#!/usr/bin/env bash
tests=()
for t in A B C D; do for i in 0 1 2; do tests+=("Sizes/GraphCost.$t/$i"); done; done
[ "${STUB_LIST-}" = nowarm ] || tests+=(GraphCostWarm.W)
[ "$(basename "$0")" = graph-cost-coldcache ] && tests+=(GraphCostColdCache.A)
tests+=(GraphCostText.M GraphCostWarmCache.P Threads/GraphCostWarmThreads.T/1 Threads/GraphCostWarmThreads.T/4 Threads/GraphCostWarmThreads.T/8)
tests+=(GraphCostMsl.W GraphCostOffline.L)
[ "${STUB_LIST-}" = nomemory ] || tests+=(GraphCostMemory.F GraphCostMemory.C GraphCostMemory.B)
[ "${STUB_LIST-}" = noruns ] || tests+=(Sizes/GraphCostRuns.R/2560x1440 Sizes/GraphCostRuns.R/3840x2160)
[ "${STUB_LIST-}" = nojudge ] || tests+=(GraphCost.TimestampsAgainstEstimates)
tests+=(GraphCost.StampGaps GraphCost.CalibrateFilter GraphCost.CalibrateFilterChain)  # listed by the binary, launched by no cost launch (want_ran below)
matching() {  # the tests a gtest filter selects
  local IFS=: p t
  for t in "${tests[@]}"; do for p in $1; do [[ "$t" == $p ]] && { echo "$t"; break; }; done; done
}
case "${1-}" in
  --gtest_list_tests)
    if [ -z "${2-}" ]; then echo "GraphCheck."; for t in A B C D E F G H I; do echo "  $t"; done; exit "${STUB_LIST_RC:-0}"; fi
    f=""
    while read -r t; do
      [ -n "$t" ] || continue
      [ "${t%%.*}" = "$f" ] || { f="${t%%.*}"; echo "$f."; }
      echo "  ${t#*.}"
    done < <(matching "${2#--gtest_filter=}")
    exit "${STUB_LIST_RC:-0}" ;;
  --gtest_filter=*) ;;
  *) echo "the binary ran outside the battery: $*" >&2; exit 3 ;;
esac
filt="${1#--gtest_filter=}"
lockfile="$TMPDIR/palladion-graph-cost-$(id -u).lock"
exec 8>>"$lockfile"
if [ "$(uname -s)" = Darwin ]; then lockf -s -t 0 8 && held=no || held=yes; else flock -n 8 && held=no || held=yes; fi
exec 8>&-
name() { [ -n "${1-}" ] && basename "$1" || echo unset; }
lc="${PALLADION_GRAPH_COST_PIPELINE_CACHE-}"
echo "cost executor=$PALLADION_GPU_EXECUTOR novalidation=$PALLADION_GPU_NO_VALIDATION cost=$PALLADION_GRAPH_COST require=$PALLADION_REQUIRE_GPU args=$* mtl=${MTL_DEBUG_LAYER-unset} vklayers=${VK_INSTANCE_LAYERS-unset} vkenable=${VK_LOADER_LAYERS_ENABLE-unset} vkdisable=${VK_LOADER_LAYERS_DISABLE-unset} vkallow=${VK_LOADER_LAYERS_ALLOW-unset} vk=$(compgen -e | grep '^VK_' | sort | tr '\n' ,) gtest=$(compgen -e | grep '^GTEST_' | tr '\n' ,) driver=${PALLADION_GRAPH_COST_DRIVER_CACHE-unset} gl=${__GL_SHADER_DISK_CACHE-unset} glpath=$(name "${__GL_SHADER_DISK_CACHE_PATH-}") xdg=$(name "${XDG_CACHE_HOME-}") glsize=${__GL_SHADER_DISK_CACHE_SIZE-unset} launch=${PALLADION_GRAPH_COST_LAUNCH-unset} layer=$(name "$lc") layerfiles=$([ -n "$lc" ] && find "$lc" -type f | wc -l | tr -d ' ' || echo -) lockheld=$held pidfile=$([ "$(cat "$TMPDIR/palladion-gpu-battery-$(id -u).pid")" = $$ ] && echo self || echo other) salt=${PALLADION_GRAPH_COST_SALT-unset} use=${PALLADION_GRAPH_COST_SALT_USE-unset} mtlsize=${MTL_SHADER_CACHE_SIZE-unset}"
echo "/SENTINEL-PATH/user-name/cpp/graph/check/cost.cpp:200: a stand-in line HOME=/SENTINEL-PATH/user-name"
case "${STUB_COST:-ok}" in sigterm) kill -TERM $$ ;; sigkill) kill -KILL $$ ;; esac
[ -z "$lc" ] || : > "$lc/pipelines.bin"
aid="${PALLADION_GRAPH_COST_APPLE_IDENTIFIER-}"
if [ -n "$aid" ]; then
  echo "apple $aid held=$(find "$STUB_CACHE/$aid" -type f 2>/dev/null | wc -l | tr -d ' ')"
  [ "${STUB_TOUCH_SHARED-}" = 1 ] && [ "${PALLADION_GRAPH_COST_LAUNCH-}" = second ] && : > "$STUB_CACHE/com.apple.metal/another-program"
  case "${STUB_APPLE-}" in
    none) ;;
    empty) mkdir -p "$STUB_CACHE/$aid/com.apple.metal" ;;
    unreadable) mkdir -p "$STUB_CACHE/$aid/com.apple.metal/locked" &&
      head -c 8192 /dev/zero > "$STUB_CACHE/$aid/com.apple.metal/functions.data" && chmod 000 "$STUB_CACHE/$aid/com.apple.metal/locked" ;;
    *) mkdir -p "$STUB_CACHE/$aid/com.apple.metal" "$STUB_CACHE/$aid/com.apple.metalfe/NIJM" \
         "$STUB_CACHE/$aid/com.apple.gpuarchiver/gpuarchiver-18d08b" &&
       head -c 8192 /dev/zero > "$STUB_CACHE/$aid/com.apple.metal/functions.data" &&
       : > "$STUB_CACHE/$aid/com.apple.metalfe/NIJM/modules.idx" &&
       : > "$STUB_CACHE/$aid/com.apple.gpuarchiver/gpuarchiver-18d08b/descriptor" ;;
  esac
fi
# The cold binary's own open-file line, as cost.cpp prints it (names relative to "<cache dir>"), with an absolute path
# beside it; and the entries of Apple's cache it was handed.
if [ "$(basename "$0")" = graph-cost-coldcache ]; then
  echo "apple parts ${PALLADION_GRAPH_COST_APPLE_PARTS-unset}"
  echo "graph-cost metal archive arm, stub process: 1 Apple cache files open under <cache dir>/org.palladion.graph-cost-cold/ (com.apple.metal 1, com.apple.metalfe 0, com.apple.gpuarchiver 0), 0 under the same entries elsewhere; open: <cache dir>/org.palladion.graph-cost-cold/com.apple.metal/16777235_434/functions.data beside /SENTINEL-PATH/user-name/x.data"
fi
# The cold binary plays Apple's cache in its folder: a salt it holds is warm (1 ms), any other cold (100 ms); under
# STUB_EVICT=1 a set MTL_SHADER_CACHE_SIZE evicts every other salt first, and under STUB_EVICT=all it keeps nothing.
ms=100
if [ "$(basename "$0")" = graph-cost-coldcache ] && [ -z "$aid" ]; then
  af="$STUB_CACHE/org.palladion.graph-cost-cold/com.apple.metal"; mkdir -p "$af"
  sv="${PALLADION_GRAPH_COST_SALT-unsalted}"
  [ -e "$af/$sv" ] && ms="${STUB_WARM_MS:-1}"
  [ -n "${MTL_SHADER_CACHE_SIZE-}" ] && [ "${STUB_EVICT-}" = all ] && find "$af" -type f -delete && ms=100
  [ -n "${MTL_SHADER_CACHE_SIZE-}" ] && [ "${STUB_EVICT-}" = 1 ] && find "$af" -type f ! -name "$sv" -delete
  head -c 8192 /dev/zero > "$af/$sv"
  [ -n "${MTL_SHADER_CACHE_SIZE-}" ] && [ "${STUB_EVICT-}" = all ] && rm -f "$af/$sv"
  if [ -n "${MTL_SHADER_CACHE_SIZE-}" ] && [ "${STUB_PROBE_LINK-}" = 1 ]; then
    mkdir -p "$STUB_CACHE/probe-elsewhere"; rm -rf "${af%/*}/com.apple.metalfe"; ln -s "$STUB_CACHE/probe-elsewhere" "${af%/*}/com.apple.metalfe"
  fi
fi
if [ "${__GL_SHADER_DISK_CACHE-}" = 1 ] || [ "${STUB_DRIVER-}" = ignores ]; then : > "${__GL_SHADER_DISK_CACHE_PATH:?}/glcache-$$"; fi
while read -r t; do
  [ -n "$t" ] || continue
  r="       OK "
  case "${STUB_COST:-ok}" in skipall) r=" SKIPPED " ;; skipone) [ "$t" = Sizes/GraphCost.C/1 ] && r=" SKIPPED " ;; esac
  [ "$filt" = "${STUB_SKIP_FILTER-}" ] && r=" SKIPPED "
  [ "$t" = GraphCostColdCache.A ] && [ "${STUB_APPLE_SHARED-}" = 1 ] && r="  FAILED  "
  [ "$t" = GraphCostColdCache.A ] && [ "${STUB_COLD_FIRST-}" = fail ] &&
    [ "${PALLADION_GRAPH_COST_LAUNCH-}" = first ] && r="  FAILED  "
  [ -n "${MTL_SHADER_CACHE_SIZE-}" ] && [ "${STUB_PROBE_FAIL-}" = 1 ] && r="  FAILED  "
  case "$t" in
    Sizes/*|GraphCostMemory.*|GraphCost.TimestampsAgainstEstimates|GraphCost.StampGaps|GraphCost.CalibrateFilter|GraphCost.CalibrateFilterChain) ;;
    GraphCostMsl.W)
      if [ -n "${PALLADION_GRAPH_COST_MSL_DIR-}" ]; then
        k=12; [ "${STUB_WRITER-}" = short ] && k=11
        for i in $(seq "$k"); do echo "msl $i salt ${PALLADION_GRAPH_COST_SALT-unset}" > "$PALLADION_GRAPH_COST_MSL_DIR/m$i.metal"; done
      fi
      [ "${STUB_WRITER-}" = fail ] && r="  FAILED  "
      [ "${STUB_WRITER-}" = exit ] && STUB_RC=1 ;;
    GraphCostOffline.L)
      od="${PALLADION_GRAPH_COST_METALLIB_DIR-}"
      echo "offline dir=$(name "$od") libs=$([ -n "$od" ] && find "$od" -name '*.metallib' | wc -l | tr -d ' ' || echo -) salt=${PALLADION_GRAPH_COST_SALT-unset}"
      echo "graph-cost metal library from data: 12 modules' metallibs (9 KB, compiled by the job before this process) loaded into 12 libraries in ${STUB_LOAD_MS:-4.5} ms (0.38 ms each)" ;;
    *) d=0123456789abcdef
       [ "$filt" = "${STUB_DIGEST_FILTER-}" ] && d=fedcba9876543210
       [ "${STUB_DIGEST-}" = none ] || [ "$filt" = "${STUB_NODIGEST_FILTER-}" ] || echo "graph-cost $PALLADION_GPU_EXECUTOR warming, $t: 36 pipelines created in $ms ms; digest $d"
       [ "$t" = GraphCostText.M ] && echo "graph-cost metal text to library alone: 12 modules' Metal text compiled to 12 libraries in ${STUB_TEXT_MS:-90} ms (7.50 ms each)" ;;
  esac
  echo "[$r] $t (3 ms)"
done < <(matching "$filt")
case "${STUB_COST:-ok}" in
  linger) sleep 30 >/dev/null 2>&1 & echo $! >> "$TMPDIR/linger" ;;
  steal) echo "$STUB_THIEF" > "$TMPDIR/palladion-gpu-battery-$(id -u).pid" ;;
esac
exit "${STUB_RC:-0}"
R
# The battery stand-in: a section per executor in STUB_SECTIONS ("metal:9:9", executor:completed:passed), each as
# run_battery.sh and gtest print it, after a line of what it was handed (vk: the names of every VK_* variable it got). Under sharding (GTEST_TOTAL_SHARDS) a section
# completes a third of its tests, as gtest would. Headers and lines carry an absolute path and assignments.
cat > "$tmp/runner" <<'R'
#!/usr/bin/env bash
ml="${PALLADION_GRAPH_CHECK_METALLIB_DIR-}"
[ -z "$ml" ] || echo "handed metallibs=$(basename "$ml") salt=$(cat "$ml/salt") settings=$(tr '\n' , < "$ml/settings") libs=$(for v in $(cat "$ml/settings"); do printf '%s:%s,' "$v" "$( [ -e "$ml/$v/refused" ] && echo refused || find "$ml/$v" -name '*.metallib' | wc -l | tr -d ' ')"; done)"
[ -n "$ml" ] || echo "handed metallibs=unset"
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
cp "$tmp/bin" "$tmp/graph-cost-coldcache"  # the archive arm's binary, beside the binary as the build puts it
# xcrun's stand-in (PLD_XCRUN, honoured inside the run's TMPDIR): -sdk macosx and then --find <tool> (a path, or a
# failure for each tool STUB_XCRUN_LACKS names), metal --version (its version line and a line with a path, written apart
# with STUB_METAL_SLOW seconds between them when it is set; a failure under STUB_METAL_RUNS=no), metal -c <flags> <src>
# -o <air> (refusing STUB_REFUSE_STD's -std, or every module under STUB_REFUSE_ALL=1, with an error naming the source's
# path), metallib <air> -o <lib> (failing under STUB_METALLIB_FAIL=1). Under STUB_XCRUN_STDOUT=1 both tools print a path and an assignment on stdout. Each call's
# arguments are added to $TMPDIR/xcrun-calls.
cat > "$tmp/xcrun" <<'R'
#!/usr/bin/env bash
[ "$1" = -sdk ] && [ "$2" = macosx ] || { echo "xcrun stand-in: no -sdk macosx: $*" >&2; exit 64; }
shift 2
echo "$*" >> "$TMPDIR/xcrun-calls"
case "$1" in
  --find)
    [[ " ${STUB_XCRUN_LACKS-} " == *" $2 "* ]] && { echo "xcrun: error: unable to find utility \"$2\"" >&2; exit 72; }
    echo "$TMPDIR/toolchain/$2" ;;
  metal)
    shift
    if [ "$1" = --version ]; then
      [ "${STUB_METAL_RUNS-}" = no ] && { echo "error: cannot execute tool 'metal' due to missing Metal Toolchain at /SENTINEL-PATH/user-name/x" >&2; exit 1; }
      echo "Apple metal version 32023.922 (metalfe-32023.922.4)"; [ -n "${STUB_METAL_SLOW-}" ] && sleep "$STUB_METAL_SLOW"
      echo "InstalledDir: /SENTINEL-PATH/user-name/bin"; exit 0
    fi
    out="" src="" std=""
    while [ "$#" -gt 0 ]; do
      case "$1" in -o) out="$2"; shift 2 ;; -std=*) std="${1#-std=}"; shift ;; -*) shift ;; *) src="$1"; shift ;; esac
    done
    [ "${STUB_XCRUN_STDOUT-}" = 1 ] && echo "metal says HOME=/SENTINEL-PATH/user-name of $src"
    if [ "${STUB_REFUSE_ALL-}" = 1 ] || { [ -n "$std" ] && [ "$std" = "${STUB_REFUSE_STD-}" ]; }; then
      echo "$src:1:10: error: invalid value '$std' in '-std=$std'" >&2; exit 1
    fi
    cat "$src" > "$out" ;;
  metallib)
    shift
    out="" in=""
    while [ "$#" -gt 0 ]; do case "$1" in -o) out="$2"; shift 2 ;; *) in="$1"; shift ;; esac; done
    [ "${STUB_XCRUN_STDOUT-}" = 1 ] && echo "metallib says HOME=/SENTINEL-PATH/user-name of $in"
    [ "${STUB_METALLIB_FAIL-}" = 1 ] && { echo "$in: error: not an AIR file" >&2; exit 1; }
    cat "$in" > "$out" ;;
  *) echo "xcrun stand-in: unknown $*" >&2; exit 64 ;;
esac
R
# getconf's stand-in: the user's cache directory is the test's own.
printf '#!/usr/bin/env bash\n[ "$1" = DARWIN_USER_CACHE_DIR ] && echo "%s/cache/"\n' "$tmp" > "$tmp/getconf"
mkdir -p "$tmp/cache"
chmod +x "$tmp"/runner "$tmp"/has "$tmp"/lacks "$tmp/bin" "$tmp/graph-cost-coldcache" "$tmp/getconf" "$tmp/xcrun"

# Every run starts from an environment with none of the variables the script reads or clears.
clean=(env -u PALLADION_GATE_HOST -u PALLADION_GRAPH_COST -u PALLADION_GPU_NO_VALIDATION -u PALLADION_GPU_API_VALIDATION_ONLY
       -u PALLADION_GPU_HANG_TESTS -u PALLADION_BATTERY_EXECUTORS -u PALLADION_LAVAPIPE_ICD -u VK_DRIVER_FILES
       -u MTL_DEBUG_LAYER)
for v in $(compgen -e); do case "$v" in GTEST_*|VK_*) clean+=(-u "$v") ;; esac; done
clean+=(PLD_RUN_BATTERY="$tmp/runner" PLD_GETCONF="$tmp/getconf" STUB_CACHE="$tmp/cache" PLD_XCRUN="$tmp/xcrun")  # after every -u: env reads the first assignment's end as its options' end
check() { rm -rf "$tmp/out"; "${clean[@]}" TMPDIR="$tmp" "$@" bash "$script" check "$tmp/bin" "$tmp/out" ${SETTINGS-} 2>&1; }
cost() { rm -rf "$tmp/out"; "${clean[@]}" TMPDIR="$tmp" "$@" bash "$script" cost "$tmp/bin" "$tmp/out" ${SETTINGS-} 2>&1; }

# 1. N3's jobs are graph-check and graph-cost, and linux is a host of neither (graph-check's until the lock defines
#    the extra; graph-cost's never, a CPU driver's cost being no GPU's).
[ "$(grep '^name = ' "$jobs" | tr '\n' ' ')" = 'name = "graph-check" name = "graph-cost" name = "graph-cost-stamp-gaps" name = "graph-cost-calibrate-filter" name = "graph-cost-preflight" name = "graph-cost-calibrate-filter-chain" ' ] || fail "n3.toml's jobs"
for j in graph-check graph-cost; do
  hosts="$(awk -v j="name = \"$j\"" '$0==j{f=1} f&&/^hosts/{print; exit}' "$jobs")"
  [ "$hosts" = 'hosts = ["mac", "l4"]' ] || fail "$j's hosts: $hosts"
done
#    graph-cost-stamp-gaps: the mini alone, timed, in no group, and its one filter GraphCost.StampGaps (run_stamp_gaps.sh).
sg="$(awk '/^\[\[job\]\]/{f=0} /^name = "graph-cost-stamp-gaps"/{f=1} f' "$jobs")"
[[ "$(grep '^hosts' <<<"$sg")" == 'hosts = ["mini"]' && "$sg" == *"timed = true"* && "$sg" != *groups* ]] || fail "graph-cost-stamp-gaps: $sg"
grep -qx "filter='GraphCost.StampGaps'" "$here/run_stamp_gaps.sh" || fail "run_stamp_gaps.sh's filter"
#    graph-cost-calibrate-filter: the same, with its one filter GraphCost.CalibrateFilter (run_calibrate_filter.sh).
cf="$(awk '/^\[\[job\]\]/{f=0} /^name = "graph-cost-calibrate-filter"/{f=1} f' "$jobs")"
[[ "$(grep '^hosts' <<<"$cf")" == 'hosts = ["mini"]' && "$cf" == *"timed = true"* && "$cf" != *groups* ]] || fail "graph-cost-calibrate-filter: $cf"
grep -qx "filter='GraphCost.CalibrateFilter'" "$here/run_calibrate_filter.sh" || fail "run_calibrate_filter.sh's filter"
chain_job="$(awk '/^\[\[job\]\]/{f=0} /^name = "graph-cost-calibrate-filter-chain"/{f=1} f' "$jobs")"
[[ "$(grep '^hosts' <<<"$chain_job")" == 'hosts = ["mini"]' && "$chain_job" == *"timed = true"* &&
   "$chain_job" == *run_calibrate_chain.sh*GraphCost.CalibrateFilterChain* ]] || fail "chain job: $chain_job"
pass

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
     VK_LAYER_SETTINGS_PATH=/x/vk_layer_settings.txt VK_ADD_LAYER_PATH=layers.d VK_LOADER_LAYERS_DISABLE='~implicit~')" || fail "inherited switches: $o"
[[ "$o" == *"executors=unset filter=GraphCheck.* novalidation=unset apionly=unset hang=unset vkdriver=unset lavapipe=unset lvplib=unset gtest= vk=VK_ADD_LAYER_PATH, addlayer=layers.d"$'\n'* ]] \
  || fail "inherited switches reached the run: $o"; pass
#    A partial run fails by name: inherited sharding is cleared (the stand-in shards when it sees it), and a run that
#    completes fewer than the binary lists fails.
o="$(STUB_SECTIONS="vulkan:9:9" check PALLADION_GATE_HOST=l4 GTEST_TOTAL_SHARDS=3 GTEST_SHARD_INDEX=0)" \
  || fail "inherited sharding reached the run: $o"; pass
if o="$(STUB_SECTIONS="metal:9:9 kosmickrisp:3:3" check PALLADION_GATE_HOST=mac)"; then fail "a partial run passed: $o"; fi
[[ "$o" == *"executor kosmickrisp completed 3 and passed 3 of the 9 GraphCheck tests; its artifacts are in the artifacts directory's kosmickrisp/ on this host"* ]] \
  || fail "a partial run: $o"; pass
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

# 5. The mode is an argument.
if o="$("${clean[@]}" bash "$script" "$tmp/bin" "$tmp/out" 2>&1)"; then fail "no mode passed: $o"; fi; pass
if o="$("${clean[@]}" bash "$script" timed "$tmp/bin" "$tmp/out" 2>&1)"; then fail "an unknown mode passed: $o"; fi
[[ "$o" == "usage: run_graph_check.sh check|cost <graph-check binary> <out> [<metal setting>...]" ]] || fail "the usage line: $o"; pass
#    The Metal settings are arguments too: each `none` or a -std value, no repeat, and cost mode takes one.
for bad in "check -std=metal4.0" "check Metal4.0" "check none none" "cost none metal4.0" "check settings" "check salt"; do
  read -r m a <<<"$bad"
  if o="$("${clean[@]}" bash "$script" "$m" "$tmp/bin" "$tmp/out" $a 2>&1)"; then fail "settings '$bad' passed: $o"; fi
  [[ "$o" == "usage: "* ]] || fail "settings '$bad': $o"
done; pass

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

# 7. Cost: the host's GPU executor, without validation, the cost switch read, every inherited switch cleared; the GPU
#    process holds the cost lock and is what the battery's pid file names, and the file goes when it is done. The
#    first launch is warming with the caches off.
if [ "$(uname -s)" = Darwin ]; then gpu=metal; else gpu=vulkan; fi
lockfile="$tmp/palladion-graph-cost-$(id -u).lock"
pidfile="$tmp/palladion-gpu-battery-$(id -u).pid"
o="$(cost PALLADION_GATE_HOST=mac GTEST_FILTER=Nothing.* GTEST_REPEAT=2 PALLADION_GPU_EXECUTOR=lavapipe MTL_DEBUG_LAYER=1 \
     PALLADION_GPU_NO_VALIDATION=0 VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LOADER_LAYERS_ENABLE='*validation' \
     VK_LOADER_LAYERS_DISABLE='*MESA*' VK_LOADER_LAYERS_ALLOW='*validation' VK_KHRONOS_VALIDATION_VALIDATE_CORE=true \
     VK_LAYER_SETTINGS_PATH=/x/vk_layer_settings.txt VK_ADD_LAYER_PATH=layers.d __GL_SHADER_DISK_CACHE=1 \
     __GL_SHADER_DISK_CACHE_SIZE=9 __GL_SHADER_DISK_CACHE_PATH=/x/gl XDG_CACHE_HOME=/x/xdg \
     PALLADION_GRAPH_COST_PIPELINE_CACHE=/x/layer PALLADION_GRAPH_COST_LAUNCH=third PALLADION_GRAPH_COST_DRIVER_CACHE=on \
     PALLADION_GRAPH_COST_SALT=0badc0de PALLADION_GRAPH_COST_SALT_USE=again MTL_SHADER_CACHE_SIZE=77)" \
  || fail "cost: $o"
#    (The same keep-list clearing as check's runs first: of the inherited VK_* only the layer search path survives. Then
#    cost mode's own switch: vkdisable is ~implicit~, every implicit layer off, over the inherited '*MESA*'; the
#    check-mode case 4 shows check mode leaves it unset. What a launch is told, and the driver's cache switches, are
#    the script's: none of the inherited ones reaches it.)
[[ "$o" == *"== $gpu (no validation)"* && "$o" == *"cost executor=$gpu novalidation=1 cost=1 require=1 args=--gtest_filter=GraphCostWarm.* mtl=unset vklayers=unset vkenable=unset vkdisable=~implicit~ vkallow=unset vk=VK_ADD_LAYER_PATH,VK_LOADER_LAYERS_DISABLE, gtest= driver=off gl=0 glpath=graph-cost-driver-cache-off xdg=graph-cost-driver-cache-off glsize=unset launch=unset layer=unset layerfiles=- lockheld=yes pidfile=self salt=f"* && "$o" != *0badc0de* && "$o" != *mtlsize=77* ]] \
  || fail "cost: $o"
[ ! -e "$pidfile" ] || fail "the cost run left the battery's pid file"; pass
#    A held cost lock refuses the run by name, without waiting and before the binary starts.
holder() { if [ "$(uname -s)" = Darwin ]; then lockf -s -t 0 9; else flock -n 9; fi; }
#    The holder publishes that it holds the lock before any contender starts (a bounded wait), so the run cannot win
#    the lock first and leave the holder to exit.
rm -f "$tmp/held"
( exec 9>>"$lockfile"; holder; : > "$tmp/held"; exec sleep 30 ) & h=$!
trap 'kill "$h" 2>/dev/null || true; rm -rf "$tmp"' EXIT  # a failure below still reaps the holder
for _ in $(seq 100); do [ -e "$tmp/held" ] && break; sleep 0.05; done
[ -e "$tmp/held" ] || fail "the test's lock holder did not take the lock"
o="$(cost 2>&1 || true)"
[[ "$o" == *"another cost run holds the GPU cost lock"* && "$o" != *"cost executor"* ]] || fail "a held lock: $o"
kill "$h"; wait "$h" 2>/dev/null || true; trap 'rm -rf "$tmp"' EXIT; pass
#    The lock is the GPU process's, inherited: a child it leaves running still holds it after the script has gone.
o="$(STUB_COST=linger cost)" || fail "linger: $o"
if o="$(cost)"; then fail "a run behind a lingering child of the GPU process started: $o"; fi
[[ "$o" == *"holds the GPU cost lock"* ]] || fail "a lingering child: $o"
kill $(cat "$tmp/linger"); rm -f "$tmp/linger"; sleep 0.2
o="$(cost)" || fail "the lock was not free once the child went: $o"; pass
#    A live pid in the battery's pid file refuses the run; a dead one is replaced; one another owner wrote is left.
sleep 30 & live=$!
echo "$live" > "$pidfile"
if o="$(cost)"; then fail "a cost run behind a live battery started: $o"; fi
[[ "$o" == *"(pid $live) holds the GPU"* && "$o" != *"cost executor"* ]] || fail "a live battery: $o"
[ "$(cat "$pidfile")" = "$live" ] || fail "a refused run touched the battery's pid file"
kill "$live"; wait "$live" 2>/dev/null || true
o="$(cost)" || fail "a dead battery's pid was not replaced: $o"
[[ "$o" == *pidfile=self* && ! -e "$pidfile" ]] || fail "a dead battery's pid: $o"
#    A pid file another owner rewrote during a launch is left, and the next launch refuses behind it, by name.
sleep 30 & thief=$!
if o="$(STUB_COST=steal STUB_THIEF=$thief cost)"; then fail "a run whose pid file another owner took passed: $o"; fi
[[ "$o" == *"launch 'warming on 1 threads, caches off, salted': a battery process (pid $thief) holds the GPU; not started"* ]] \
  || fail "steal: $o"
[ "$(cat "$pidfile")" = "$thief" ] || fail "a pid file another owner wrote was removed"
kill "$thief"; wait "$thief" 2>/dev/null || true; rm -f "$pidfile"; pass

# 8. Cost fails by name unless every launch completed each test its filter lists OK: all skipped, one skipped, one
#    launch skipped, a family the binary does not list, a listing that fails, the binary's own failure, and the linux
#    role.
if o="$(STUB_COST=skipall cost)"; then fail "an all-skipped cost run passed: $o"; fi
for want in "launch 'the kernels': the cost family Sizes/GraphCost completed 0 of its 12 tests" \
            "launch 'warming, caches off, salted': the cost family GraphCostWarm completed 0 of its 1 tests" \
            "launch 'warming on 8 threads, caches off, salted': the cost family Threads/GraphCostWarmThreads completed 0 of its 1 tests" \
            "launch 'warming, layer cache on, third process, salted': the cost family GraphCostWarmCache completed 0 of its 1 tests"; do
  [[ "$o" == *"$want"* ]] || fail "all skipped, no line '$want': $o"
done; pass
if o="$(STUB_COST=skipone cost)"; then fail "a cost run with a skip passed: $o"; fi
[[ "$o" == *"launch 'the kernels': the cost family Sizes/GraphCost completed 11 of its 12 tests"* && "$o" != *"family GraphCostWarm"* ]] \
  || fail "one skipped: $o"; pass
if o="$(STUB_SKIP_FILTER='Threads/GraphCostWarmThreads.*/4' cost)"; then fail "a launch whose test skipped passed: $o"; fi
[[ "$o" == *"launch 'warming on 4 threads, caches off, salted': the cost family Threads/GraphCostWarmThreads completed 0 of its 1 tests"* ]] \
  || fail "one launch skipped: $o"
[[ "$(grep -c 'completed 0 of its' <<<"$o")" = 1 && "$o" == *"args=--gtest_filter=Sizes/GraphCost.*"* ]] \
  || fail "a launch's failure stopped the others, or failed them: $o"; pass
if o="$(STUB_LIST=nowarm cost)"; then fail "a listing without GraphCostWarm passed: $o"; fi
[[ "$o" == *"lists no GraphCostWarm test"* && "$o" != *"cost executor"* ]] || fail "a missing family: $o"; pass
if o="$(STUB_LIST=nomemory cost)"; then fail "a listing without GraphCostMemory passed: $o"; fi
[[ "$o" == *"lists no GraphCostMemory test"* && "$o" != *"cost executor"* ]] || fail "a missing memory family: $o"; pass
if o="$(STUB_LIST=noruns cost)"; then fail "a listing without Sizes/GraphCostRuns passed: $o"; fi
[[ "$o" == *"lists no Sizes/GraphCostRuns test"* && "$o" != *"cost executor"* ]] || fail "a missing runs family: $o"; pass
#    Case (f)'s judge (the only job that runs it unvalidated) is required by its exact name before any launch.
if o="$(STUB_LIST=nojudge cost)"; then fail "a listing without GraphCost.TimestampsAgainstEstimates passed: $o"; fi
[[ "$o" == *"lists no GraphCost.TimestampsAgainstEstimates test"* && "$o" != *"cost executor"* ]] || fail "a missing judge: $o"; pass
if o="$(STUB_SKIP_FILTER='GraphCostMemory.*' cost)"; then fail "a memory launch whose tests skipped passed: $o"; fi
[[ "$o" == *"launch 'the memory arms': the cost family GraphCostMemory completed 0 of its 3 tests"* \
   && "$(grep -c 'completed 0 of its' <<<"$o")" = 1 ]] || fail "the memory launch skipped: $o"; pass
if o="$(STUB_LIST_RC=1 cost)"; then fail "a failed cost listing passed: $o"; fi
[[ "$o" == *"the binary's test listing failed"* && "$o" != *"cost executor"* ]] || fail "a failed cost listing: $o"; pass
if o="$(STUB_RC=1 cost)"; then fail "the binary's failure passed: $o"; fi
[ ! -e "$pidfile" ] || fail "a failed run left the battery's pid file"; pass
if o="$(cost PALLADION_GATE_HOST=linux)"; then fail "a cost run on linux passed: $o"; fi
[[ "$o" != *"cost executor"* ]] || fail "linux ran the binary: $o"; pass
#    A pid that cannot be published keeps the binary from starting, and the failure names no path.
mkdir "$pidfile"
if o="$(cost)"; then fail "a run whose pid could not be published passed: $o"; fi
[[ "$o" == *"the GPU process could not publish its pid; not started"* && "$o" != *"cost executor"* && "$o" != *"$tmp"* ]] \
  || fail "an unpublished pid: $o"
rmdir "$pidfile"; pass
#    A GPU process killed by a signal fails the run, and neither the shell's report nor anything else carries a path or
#    an assignment, in the output or the log.
for sig in sigterm sigkill; do
  if o="$(STUB_COST=$sig cost)"; then fail "a run killed by $sig passed: $o"; fi
  log="$(cat "$tmp/out/graph-cost.log")"
  [[ "$o" == *"cost executor"* && "$o$log" != *SENTINEL* && "$o$log" != *"$tmp"* && "$o$log" != *"$here"* ]] \
    || fail "$sig: a path passed: $o"
  ! grep -Eq '[A-Z][A-Z0-9_]+=' <<<"$o$log" || fail "$sig: an assignment passed: $o"
  [ ! -e "$pidfile" ] || fail "$sig: the pid file was left"
done; pass
#    What it prints and writes carries no path and no assignment.
o="$(cost)" || fail "cost: $o"
o_all="$o"
log="$(cat "$tmp/out/graph-cost.log")"
[[ "$o" != *SENTINEL* && "$log" != *SENTINEL* && "$o" != *"$tmp"* && "$log" != *"$tmp"* ]] || fail "a path passed: $o"
! grep -Eq '[A-Z][A-Z0-9_]+=' <<<"$o$log" || fail "an assignment passed: $o"; pass

# 9. The launches: each arm a process of its own, in order, each told what it is and nothing inherited; the layer's
#    cache one directory, made empty before the first of its three launches and kept between them; the driver's
#    cache switched per launch, its directory the job's own, and its state after each launch the run's own line.
o="$o_all"
#    (By the launches' own lines, and the tests each ran: a filter's "*/1" reads as a path to the output's filter.)
launches="$(sed -n 's/^graph-cost launch: //p' <<<"$o" | tr '\n' '|')"
want_launches='warming, caches off, salted|warming on 1 threads, caches off, salted|'
want_launches+='warming on 4 threads, caches off, salted|warming on 8 threads, caches off, salted|'
want_launches+='warming, layer cache on, first process, salted|warming, layer cache on, second process, salted|'
want_launches+='warming, layer cache on, third process, salted|warming, caches off, unsalted|'
want_launches+='warming, caches off, unsalted again|'
[ "$gpu" = metal ] && want_launches+="text to library alone, caches off, salted|"
[ "$gpu" = metal ] && want_launches+="warming, Apple's cache empty, layer cache empty, salted|"
[ "$gpu" = metal ] && want_launches+="warming, Apple's cache empty, layer cache full, salted|"
[ "$gpu" = metal ] && want_launches+="text to library alone, Apple's cache empty, salted|"
[ "$gpu" = metal ] && want_launches+="eviction probe, salt C|eviction probe, salt C again|"
[ "$gpu" = metal ] && want_launches+="eviction probe, salt A|eviction probe, salt B|eviction probe, salt A again|"
[ "$gpu" = vulkan ] && want_launches+='warming, driver cache on, empty directory, salted|'
[ "$gpu" = vulkan ] && want_launches+='warming, driver cache on, the directory the previous launch filled, salted|'
[ "$gpu" = vulkan ] && want_launches+='warming, driver cache on, unsalted|warming, driver cache on, unsalted again|'
[ "$gpu" = metal ] && want_launches+="library from data, salted|"
want_launches+='the kernels|the memory arms|the runs (L8)|the judge (case f)|'
[ "$launches" = "$want_launches" ] || fail "the launches: '$launches'"
[[ "$o" == *"graph-cost $gpu: every launch runs with the Vulkan loader's implicit layers disabled"*"every implicit Vulkan layer off"* ]] || fail "the implicit layers' line: $o"
nl=$(tr -cd '|' <<<"$want_launches" | wc -c | tr -d ' ')
ran="$(grep -o '^\[       OK \] [^ ]*' <<<"$o" | sed 's/.* //' | tr '\n' ' ')"
want_ran="GraphCostWarm.W Threads/GraphCostWarmThreads.T/1 Threads/GraphCostWarmThreads.T/4 Threads/GraphCostWarmThreads.T/8 "
want_ran+="GraphCostWarmCache.P GraphCostWarmCache.P GraphCostWarmCache.P GraphCostWarm.W GraphCostWarm.W "
[ "$gpu" = metal ] && want_ran+="GraphCostText.M GraphCostColdCache.A GraphCostColdCache.A GraphCostText.M GraphCostWarm.W GraphCostWarm.W GraphCostWarm.W GraphCostWarm.W GraphCostWarm.W "
[ "$gpu" = vulkan ] && want_ran+="GraphCostWarm.W GraphCostWarm.W GraphCostWarm.W GraphCostWarm.W "
[ "$gpu" = metal ] && want_ran+="GraphCostOffline.L "
for t in A B C D; do for i in 0 1 2; do want_ran+="Sizes/GraphCost.$t/$i "; done; done
want_ran+="GraphCostMemory.F GraphCostMemory.C GraphCostMemory.B "
want_ran+="Sizes/GraphCostRuns.R/2560x1440 Sizes/GraphCostRuns.R/3840x2160 "
want_ran+="GraphCost.TimestampsAgainstEstimates "
[ "$ran" = "$want_ran" ] || fail "the tests each launch ran: '$ran'"
#    The layer's cache: the same directory, empty at the first launch, holding what the earlier one wrote at the next.
for want in "launch=first layer=graph-cost-layer-cache layerfiles=0 " "launch=second layer=graph-cost-layer-cache layerfiles=1 " \
            "launch=third layer=graph-cost-layer-cache layerfiles=1 "; do
  [[ "$o" == *"$want"* ]] || fail "the layer cache's launches, no '$want': $o"
done
[ "$(grep -c 'layer=unset layerfiles=-' <<<"$o")" = "$((nl - 3 - $([ "$gpu" = metal ] && echo 2 || echo 0)))" ] \
  || fail "the layer cache elsewhere: $o"
#    A second run starts the layer's cache empty again (the directory is the run's, not left over).
o2="$(cost)" || fail "cost again: $o2"
[[ "$o2" == *"launch=first layer=graph-cost-layer-cache layerfiles=0 "* ]] || fail "a second run's first launch: $o2"
#    The driver's cache: off (0) in every launch but the two that turn it on, each kind in a directory of its own.
[ "$(grep -c 'driver=off gl=0 glpath=graph-cost-driver-cache-off xdg=graph-cost-driver-cache-off ' <<<"$o")" = \
  "$((nl - $([ "$gpu" = vulkan ] && echo 4 || echo 0)))" ] || fail "the driver cache off: $o"
if [ "$gpu" = vulkan ]; then
  [ "$(grep -c 'driver=on gl=1 glpath=graph-cost-driver-cache-on xdg=graph-cost-driver-cache-on ' <<<"$o")" = 4 ] \
    || fail "the driver cache on: $o"
  [[ "$o" == *"launch 'warming, caches off, salted': the driver's cache directory (artifacts' graph-cost-driver-cache-off/) is empty after it"* \
     && "$o" == *"launch 'warming, driver cache on, empty directory, salted': the driver's cache directory (artifacts' graph-cost-driver-cache-on/) holds 1 files after it"* ]] \
    || fail "the driver cache's lines: $o"
  #  A driver that ignores its switch fills the off directory, and the run says so, by launch.
  o3="$(STUB_DRIVER=ignores cost)" || fail "a driver ignoring its switch: $o3"
  [[ "$o3" == *"launch 'warming, caches off, salted': the driver's cache directory (artifacts' graph-cost-driver-cache-off/) holds 1 files after it: the driver did not honour its switch off"* ]] \
    || fail "a driver ignoring its switch: $o3"
else
  [[ "$o" != *"the driver's cache directory"* ]] || fail "a driver cache line on Metal: $o"
fi
pass

# 10. The salts: a salt per cold arm, drawn at least 0xF0000000, each new to the run; the layer cache's three processes
#     share theirs, the first told it is new and the others that it is the same again; the driver-cache pair on Linux
#     likewise; the unsalted launches get none, and nothing inherited reaches a launch.
salts="$(awk '/^cost executor=/ { for (i = 1; i <= NF; i++) { split($i, kv, "="); f[kv[1]] = kv[2] }
                                     print f["launch"], f["salt"], f["use"] }' <<<"$o")"
[ "$(wc -l <<<"$salts" | tr -d ' ')" = "$nl" ] || fail "a launch without its line: $salts"
[ "$(tail -2 <<<"$salts" | tr '\n' ,)" = "unset unset unset,unset unset unset," ] \
  || fail "the kernels' or the memory arms' launch was salted: $salts"
cold="$(sed -n '1p;2p;3p;4p' <<<"$salts")"
while read -r _ sv use; do
  [[ "$sv" =~ ^f[0-9a-f]{7}$ && "$use" = new ]] || fail "a cold arm's salt '$sv' ($use): $salts"
done <<<"$cold"
[ "$(awk '{print $2}' <<<"$cold" | sort -u | wc -l | tr -d ' ')" = 4 ] || fail "the cold arms share a salt: $salts"
layer="$(sed -n '5p;6p;7p' <<<"$salts")"
[ "$(awk '{print $1, $3}' <<<"$layer" | tr '\n' ,)" = "first new,second again,third again," ] || fail "the layer arm's uses: $layer"
[ "$(awk '{print $2}' <<<"$layer" | sort -u | wc -l | tr -d ' ')" = 1 ] || fail "the layer arm's salts differ: $layer"
grep -q "$(awk 'NR==1{print $2}' <<<"$layer")" <<<"$cold" && fail "the layer arm reused a cold arm's salt: $salts"
[ "$(sed -n '8p;9p' <<<"$salts" | awk '{print $2, $3}' | tr '\n' ,)" = "unset unset,unset unset," ] || fail "the unsalted launches: $salts"
if [ "$gpu" = metal ]; then
  #  The text-to-library launches (the shared folder's, then the archive arm's): each a salt of its own, new.
  tx="$(awk 'NR==10 || NR==13 {print $2, $3}' <<<"$salts" | tr '\n' ,)"
  [[ "$tx" =~ ^f[0-9a-f]{7}\ new,f[0-9a-f]{7}\ new,$ ]] || fail "the text-to-library launches' salts: $salts"
  [ "$(awk '$2 ~ /^f/ && $3 == "new" {print $2}' <<<"$salts" | sort | uniq -d)" = "" ] || fail "a new salt drawn twice: $salts"
fi
if [ "$gpu" = vulkan ]; then
  d="$(sed -n '10p;11p' <<<"$salts")"
  [[ "$(awk '{print $3}' <<<"$d" | tr '\n' ,)" = "new,again," && "$(awk '{print $2}' <<<"$d" | sort -u | wc -l | tr -d ' ')" = 1 ]] \
    || fail "the driver-cache pair's salt: $d"
  [ "$(sed -n '12p;13p' <<<"$salts" | awk '{print $2}' | tr '\n' ,)" = "unset,unset," ] || fail "the driver-cache unsalted: $salts"
  [[ "$(sed -n '10p' <<<"$salts" | awk '{print $2}')" =~ ^f[0-9a-f]{7}$ ]] || fail "the driver-cache pair's salt: $salts"
fi
#     Every arm's salt is new to the run: as many distinct salts as arms.
[ "$(awk '$2 != "unset" {print $2}' <<<"$salts" | sort -u | wc -l | tr -d ' ')" = "$([ "$gpu" = metal ] && echo 12 || echo 6)" ] \
  || fail "salts shared between arms: $salts"
#     A second run draws new salts.
[ "$(grep -o ' salt=f[0-9a-f]*' <<<"$o" | sed -n 1p)" != "$(grep -o ' salt=f[0-9a-f]*' <<<"$o2" | sed -n 1p)" ] \
  || fail "a second run drew the same salt"
if [ "$gpu" = metal ]; then
  a="$(sed -n '11p;12p' <<<"$salts")"
  [[ "$(awk '{print $1, $3}' <<<"$a" | tr '\n' ,)" = "first new,second again," && \
     "$(awk '{print $2}' <<<"$a" | sort -u | wc -l | tr -d ' ')" = 1 ]] || fail "the archive arm's salt: $salts"
fi
pass

# 11. Every warming launch's dispatches wrote the same bytes (every launch but the kernels', the memory arms', the
#     runs' and the judge's): one digest across them, said once; one launch's digest
#     differing, or no digest at all, fails the run by name.
[[ "$o" == *"graph-cost $gpu warming: every launch's dispatches wrote the same bytes (digest 0123456789abcdef, $((nl - 4 - $([ "$gpu" = metal ] && echo 3 || echo 0))) launches)"* ]] \
  || fail "the digest line: $o"
if o4="$(STUB_DIGEST_FILTER='Threads/GraphCostWarmThreads.*/4' cost)"; then fail "differing digests passed: $o4"; fi
[[ "$o4" == *"the warming launches' dispatches differ in what they wrote"* && "$o4" == *"1 fedcba9876543210"* ]] \
  || fail "differing digests: $o4"
if o4="$(STUB_NODIGEST_FILTER='Threads/GraphCostWarmThreads.*/4' cost)"; then fail "one launch's missing digest passed: $o4"; fi
[[ "$o4" == *"launch 'warming on 4 threads, caches off, salted': 0 digests of its dispatches, not one"* ]] \
  || fail "one launch without its digest: $o4"
if o4="$(STUB_DIGEST=none cost)"; then fail "no digest passed: $o4"; fi
[[ "$o4" == *"no warming launch gave the digest of its dispatches"* ]] || fail "no digest: $o4"
pass

# 12. The archive arm (macOS): graph-cost-coldcache, told the job's identifier, under a folder of Apple's cache that is
#     removed before each of its two processes (each finds it empty) and after the arm; the folder's state after each
#     read back. The delete is checked: anything in the folder but com.apple.metal, or a link, or a folder Apple's
#     cache did not use, refuses by name and deletes nothing; the shared com.apple.metal at the top is never touched.
if [ "$gpu" = metal ]; then
  af="$tmp/cache/org.palladion.graph-cost-cold"
  mkdir -p "$tmp/cache/com.apple.metal" "$af/com.apple.metal"; : > "$tmp/cache/com.apple.metal/othersprogram.data"
  : > "$af/com.apple.metal/stale"
  o="$(cost)" || fail "the archive arm: $o"
  [ "$(grep -c '^apple org.palladion.graph-cost-cold held=0$' <<<"$o")" = 2 ] || fail "the arm's folder not emptied first: $o"
  [[ "$o" == *"after the archive arm's first process: <cache dir>/org.palladion.graph-cost-cold holds com.apple.metal 1 files, "*" KB; com.apple.metalfe 1 files, "*" KB; com.apple.gpuarchiver 1 files, "*" KB"* ]] \
    || fail "the arm's folder line: $o"
  [[ "$o" == *"archive arm, before its second process: Apple's cache emptied, removed: com.apple.metal (1 files), com.apple.metalfe (1 files), com.apple.gpuarchiver (1 files)"* ]] \
    || fail "the entries emptied before the second half: $o"
  [ ! -e "$af" ] || fail "the arm's folder was left"
  [ -e "$tmp/cache/com.apple.metal/othersprogram.data" ] || fail "the shared com.apple.metal was touched"
  mkdir -p "$af"; : > "$af/mine"
  if o="$(cost)"; then fail "a folder holding something else was removed: $o"; fi
  [[ "$o" == *"holds what is not one of Apple's entries (com.apple.metal com.apple.metalfe com.apple.gpuarchiver, each a real directory): mine (not an entry of Apple's cache); nothing removed"* && -e "$af/mine" ]] \
    || fail "a foreign entry: $o"
  rm -rf "$af"; mkdir -p "$tmp/elsewhere/com.apple.metal"; ln -s "$tmp/elsewhere" "$af"
  if o="$(cost)"; then fail "a link was followed: $o"; fi
  [[ "$o" == *"is not a real directory; nothing removed"* && -e "$tmp/elsewhere/com.apple.metal" ]] || fail "a link: $o"
  rm -f "$af"
  if o="$(STUB_APPLE=none cost)"; then fail "an arm whose folder Apple's cache never used passed: $o"; fi
  [[ "$o" == *"does not exist: Apple's cache did not use the arm's folder"* ]] || fail "an unused folder: $o"
  rm -rf "$af"
  if o="$(STUB_APPLE=empty cost)"; then fail "an arm whose folder Apple's cache left empty passed: $o"; fi
  [[ "$o" == *"holds com.apple.metal 0 files, 0 KB; com.apple.metalfe absent; com.apple.gpuarchiver absent: Apple's cache wrote nothing readable in com.apple.metal"* ]] \
    || fail "an empty folder: $o"
  [ ! -e "$af" ] || fail "an empty folder was left behind"
  #   A stand-in for getconf that answers outside the run's TMPDIR is refused, and nothing there is removed.
  #   (A real directory beside the run's TMPDIR, holding the arm's folder; and one reached through a link and "..".)
  mkdir -p "$tmp/outside" "$tmp/sibling/org.palladion.graph-cost-cold/com.apple.metal"
  printf '#!/usr/bin/env bash\necho "%s/sibling/"\n' "$tmp" > "$tmp/getconf-out"; chmod +x "$tmp/getconf-out"
  if o="$("${clean[@]}" TMPDIR="$tmp/outside" PLD_GETCONF="$tmp/getconf-out" bash "$script" cost "$tmp/bin" "$tmp/out" 2>&1)"; then
    fail "a getconf answer outside TMPDIR passed: $o"
  fi
  [[ "$o" == *"a stand-in for getconf answered outside the run's TMPDIR; nothing removed"* &&
     -d "$tmp/sibling/org.palladion.graph-cost-cold/com.apple.metal" ]] || fail "getconf outside: $o"
  mkdir -p "$tmp/outside/deep"; ln -s "$tmp/sibling" "$tmp/outside/link"
  printf '#!/usr/bin/env bash\necho "%s/outside/link/../outside/deep/.."\n' "$tmp" > "$tmp/getconf-out"
  if o="$("${clean[@]}" TMPDIR="$tmp/outside" PLD_GETCONF="$tmp/getconf-out" bash "$script" cost "$tmp/bin" "$tmp/out" 2>&1)"; then
    fail "a getconf answer through a link outside TMPDIR passed: $o"
  fi
  [[ "$o" == *"answered outside the run's TMPDIR"* && -d "$tmp/sibling/org.palladion.graph-cost-cold/com.apple.metal" ]] \
    || fail "getconf through a link: $o"
  pass
#     The eviction probe: five processes in the arm's folder, MTL_SHADER_CACHE_SIZE set for them alone to one and a half
# times what     the archive arm's first process left in com.apple.metal; a control (salt C, C again), then salts A, B,
# A again.     C again warm and A again cold reads as eviction shown; C again cold as a size that keeps nothing;
# everything warm     as uninformative. Each again-process is set against the text-to-library step's time.
  o="$(cost)" || fail "the eviction probe: $o"
  o_probe="$o"
  [ "$(grep -c 'mtlsize=12288$' <<<"$o")" = 5 ] || fail "the probe's size reached other launches, or not its own: $o"
  [ "$(grep -c 'mtlsize=unset$' <<<"$o")" = "$((nl - 5))" ] || fail "MTL_SHADER_CACHE_SIZE outside the probe: $o"
  [[ "$o" == *"MTL_SHADER_CACHE_SIZE 12288 (one and a half times the 8192 bytes the archive arm's first process left"* ]] \
    || fail "the probe's size line: $o"
  p="$(awk '/^cost executor=/ && /mtlsize=12288$/ { for (i = 1; i <= NF; i++) { split($i, kv, "="); f[kv[1]] = kv[2] }
                                                      print f["salt"], f["use"] }' <<<"$o" | tr '\n' ,)"
  [[ "$p" =~ ^(f[0-9a-f]{7})\ new,(f[0-9a-f]{7})\ again,(f[0-9a-f]{7})\ new,(f[0-9a-f]{7})\ new,(f[0-9a-f]{7})\ again,$ &&
     "${BASH_REMATCH[1]}" = "${BASH_REMATCH[2]}" && "${BASH_REMATCH[3]}" = "${BASH_REMATCH[5]}" &&
     "${BASH_REMATCH[1]}" != "${BASH_REMATCH[3]}" && "${BASH_REMATCH[3]}" != "${BASH_REMATCH[4]}" &&
     "${BASH_REMATCH[1]}" != "${BASH_REMATCH[4]}" ]] || fail "the probe's salts: $p"
  [[ "$o" == *"salt C 100 ms, C again 1 ms (against the text step 90 ms and the first process 100 ms: both found); salt A 100 ms, salt B 100 ms, A again 1 ms (against the text step 90 ms and the first process 100 ms: both found): everything again warm: uninformative"* ]] \
    || fail "the probe's verdict: $o"
  [[ "$o" != *"eviction shown"* ]] || fail "eviction claimed without it: $o"
  [ ! -e "$af" ] || fail "the probe left the arm's folder"
  [[ "$o" == *"archive arm, after its processes: Apple's cache emptied, removed: com.apple.metal ("* &&
     "$o" == *"eviction probe, after its processes: Apple's cache emptied, removed: com.apple.metal ("* ]] \
    || fail "the removals at the arm's and the probe's ends say what went: $o"
  o="$(STUB_EVICT=1 cost)" || fail "the eviction probe, evicting: $o"
  [[ "$o" == *"C again 1 ms (against the text step 90 ms and the first process 100 ms: both found); salt A 100 ms, salt B 100 ms, A again 100 ms (against the text step 90 ms and the first process 100 ms: libraries and pipelines paid again): C again warm and A again cold: eviction shown at this size"* ]] \
    || fail "an eviction: $o"
  o="$(STUB_EVICT=all cost)" || fail "the eviction probe, a size that keeps nothing: $o"
  [[ "$o" == *"C again 100 ms ("*"): C again cold: the size keeps nothing, uninformative about eviction"* && "$o" != *"eviction shown"* ]] \
    || fail "a size that keeps nothing: $o"
  #   Attribution: a tie between the references, or a first process not above the text step, is unresolved; a time at
  #   the text step's, apart from the others, is the libraries alone.
  o="$(STUB_EVICT=1 STUB_TEXT_MS=100 cost)" || fail "the eviction probe, text step equal to the first process: $o"
  [[ "$o" == *"A again 100 ms (unresolved: no text-to-library time, or the first process not above it)"* ]] \
    || fail "an again-process with no yardstick: $o"
  o="$(STUB_WARM_MS=60 STUB_TEXT_MS=60 cost)" || fail "the eviction probe, a text-only hit: $o"
  [[ "$o" == *"A again 60 ms (against the text step 60 ms and the first process 100 ms: the libraries paid again, the pipelines found)"* &&
     "$o" == *"C again cold: the size keeps nothing"* && "$o" != *"eviction shown"* ]] || fail "an again-process at the text step's time: $o"
  o="$(STUB_WARM_MS=35 STUB_TEXT_MS=90 cost)" || fail "the eviction probe, a time near no reference: $o"
  [[ "$o" == *"A again 35 ms (against the text step 90 ms and the first process 100 ms: unresolved)"* ]] \
    || fail "an again-process near no reference: $o"
  #   The folder or one of Apple's entries turned into a link between processes stops the probe before the next one.
  if o="$(STUB_PROBE_LINK=1 cost)"; then fail "a probe whose folder held a link went on: $o"; fi
  [[ "$o" == *"after the eviction probe's salt C, not a real directory: <cache dir>/org.palladion.graph-cost-cold/com.apple.metalfe; the probe stops"* &&
     "$o" == *"launch: eviction probe, salt C"* && "$o" != *"launch: eviction probe, salt C again"* ]] \
    || fail "a link between probe processes: $o"
  rm -rf "$af" "$tmp/cache/probe-elsewhere"
  pass
#     The probe runs only behind the archive arm's isolation: a process of the arm holding an Apple cache file outside
#     its folder fails the arm, and no process is then given the small cache size.
  if o="$(STUB_APPLE_SHARED=1 cost)"; then fail "an arm whose cache was not its own passed: $o"; fi
  [[ "$o" != *"launch: eviction probe"* && "$o" != *mtlsize=[0-9]* && ! -e "$af" ]] || fail "the probe ran behind a failed arm: $o"
  [[ "$o" == *"eviction probe not run: the archive arm failed (its open-file assertion"* ]] || fail "the failed arm's stop line: $o"
  pass
#     A loop that stops on its own launch's failure sees it whatever failed before: an earlier launch failed (a skipped
#     threaded test) and the archive arm's first process fails, so its second never starts; the probe (which runs only
#     after a clean archive arm) stops at its first failing process.
  if o="$(STUB_SKIP_FILTER='Threads/GraphCostWarmThreads.*/4' STUB_COLD_FIRST=fail cost)"; then
    fail "an archive arm whose first process failed passed: $o"
  fi
  [[ "$o" == *"launch: warming, Apple's cache empty, layer cache empty, salted"* &&
     "$o" != *"launch: warming, Apple's cache empty, layer cache full, salted"* ]] \
    || fail "the archive arm's second process ran after its first failed behind an earlier failure: $o"
  if o="$(STUB_PROBE_FAIL=1 cost)"; then fail "a probe whose first process failed passed: $o"; fi
  [[ "$o" == *"launch: eviction probe, salt C"* && "$o" != *"launch: eviction probe, salt C again"* ]] \
    || fail "the probe went on after its first process failed: $o"
  pass
#     The shared folder is listed (metadata only) before and after the arm: unchanged, the probe runs; changed or
#     unreadable, the probe is skipped as inconclusive and the run still passes; the listing's names are never printed.
  [[ "$o_probe" == *"the shared com.apple.metal folder (that folder only, not the shared com.apple.metalfe or com.apple.gpuarchiver) before the archive arm: 1 entries"* &&
     "$o_probe" == *"the shared com.apple.metal folder (that folder only, not the shared com.apple.metalfe or com.apple.gpuarchiver) after the archive arm: 1 entries, unchanged"* &&
     "$o_probe" == *"launch: eviction probe, salt A"* ]] || fail "an unchanged shared folder: $o_probe"
  o="$(STUB_TOUCH_SHARED=1 cost)" || fail "a shared folder another program wrote failed the run: $o"
  [[ "$o" == *"after the archive arm: 2 entries, CHANGED"* && "$o" == *"eviction probe not run: inconclusive: the shared folder changed during the arm"* &&
     "$o" != *"launch: eviction probe"* ]] || fail "a changed shared folder: $o"
  [[ "$o$(cat "$tmp/out/graph-cost.log")" != *another-program* && "$o" != *othersprogram* ]] || fail "the listing's names were printed: $o"
  rm -f "$tmp/cache/com.apple.metal/another-program"
  chmod 000 "$tmp/cache/com.apple.metal"
  o="$(cost)" || { chmod 755 "$tmp/cache/com.apple.metal"; fail "an unreadable shared folder failed the run: $o"; }
  chmod 755 "$tmp/cache/com.apple.metal"
  [[ "$o" == *"eviction probe not run: inconclusive: the shared com.apple.metal folder's listing could not be read"* ]] \
    || fail "an unreadable shared folder: $o"
  [ -e "$tmp/cache/com.apple.metal/othersprogram.data" ] || fail "the shared folder was touched"
  [[ "$o" == *"the shared com.apple.metal folder's listing (cd and find) exited 1"* ]] || fail "the listing's status: $o"
  pass
#     A command handed the cache directory that fails has its stderr printed scrubbed beside the script's message:
#     the cause appears, the stand-in cache directory's path (as given, or resolved) nowhere in output or log.
  phys="$(cd -P "$tmp" && pwd -P)"
  noleak() { [[ "$1" != *"$tmp/"* && "$1" != *"$phys/"* && "$(cat "$tmp/out/graph-cost.log")" != *"$tmp/"* &&
                "$(cat "$tmp/out/graph-cost.log")" != *"$phys/"* ]]; }
  mkdir -p "$af/com.apple.metal"; chmod 000 "$af"
  if o="$(cost)"; then chmod 755 "$af"; fail "an unlistable arm folder passed: $o"; fi
  chmod 755 "$af"
  [[ "$o" == *"could not be listed; nothing removed"* && "$o" == *"find said: find: <cache dir>/org.palladion.graph-cost-cold: Permission denied"* ]] \
    && noleak "$o" || fail "a failed listing's cause: $o"
  rm -rf "$af"; mkdir -p "$af/com.apple.metal/sub"; : > "$af/com.apple.metal/sub/file"; chmod 555 "$af/com.apple.metal/sub"
  if o="$(cost)"; then chmod 755 "$af/com.apple.metal/sub"; fail "an unremovable arm folder passed: $o"; fi
  chmod 755 "$af/com.apple.metal/sub"
  [[ "$o" == *"could not be removed from the checked folder"* && "$o" == *"cd or rm said: rm: com.apple.metal/sub"* ]] \
    && noleak "$o" || fail "a failed removal's cause: $o"
  rm -rf "$af"
  if o="$(STUB_APPLE=unreadable cost)"; then fail "an unreadable read-back passed: $o"; fi
  chmod -R 755 "$af" 2>/dev/null || true
  [[ "$o" == *"find or du said: "*"<cache dir>/org.palladion.graph-cost-cold/com.apple.metal/locked"* ]] \
    && noleak "$o" || fail "a failed read-back's cause: $o"
  rm -rf "$af"
  pass

# 13. The delete's list (the Phase 1 writer's four checks): (1) exact names, no prefix or glob; (2) a listed name that is
#     a link or not a directory is refused by name and not followed; (3) the refusal names every entry it refused;
#     (4) the remove-first of a run finds a folder an earlier run left, and goes through the same checked function.
  mkdir -p "$af/com.apple.metal" "$af/com.apple.metal.bak" "$af/com.apple.metalx" "$tmp/elsewhere2/keep"
  : > "$af/mine"; : > "$af/com.apple.gpuarchiver"; ln -s "$tmp/elsewhere2" "$af/com.apple.metalfe"
  : > "$af/"$'a\nb'; : > "$af/"$'\xc3\xa9'; : > "$af/"$'\xc3\xbc'
  if o="$(cost)"; then fail "a folder holding entries outside the list was removed: $o"; fi
  r="$(grep "holds what is not one of Apple's entries" <<<"$o" | sed -n 1p)"
  for e in "com.apple.metal.bak (not an entry of Apple's cache)" "com.apple.metalx (not an entry of Apple's cache)" \
           "mine (not an entry of Apple's cache)" "com.apple.gpuarchiver (not a directory)" \
           "com.apple.metalfe (a symbolic link)" "\$'a\\nb' (not an entry of Apple's cache)"; do
    [[ "$r" == *"$e"* ]] || fail "the refusal does not name $e: $o"
  done
  [[ "$r" != *" com.apple.metal ("* && "$r" == *"; nothing removed" ]] || fail "the refusal: $r"
  #   Two names that differ only outside ASCII, of one byte length, print differently.
  #   (Each refusal is one line: the arm's remove-first and its removal after the arm say the same.)
  [ "$(grep "holds what is not one of Apple's entries" <<<"$o" | sort -u | wc -l | tr -d ' ')" = 1 ] \
    || fail "the refusal is not one line: $o"
  n1="$(printf '%q' $'\xc3\xa9')"; n2="$(printf '%q' $'\xc3\xbc')"
  [[ "$n1" != "$n2" && "$r" == *"$n1 (not an entry"* && "$r" == *"$n2 (not an entry"* ]] \
    || fail "two non-ASCII names print alike or not at all: $r"
  [[ -d "$af/com.apple.metal" && -d "$af/com.apple.metal.bak" && -e "$af/mine" && -L "$af/com.apple.metalfe" &&
     -e "$tmp/elsewhere2/keep" ]] || fail "a refused folder was touched"
  [[ "$o" != *"launch: warming, Apple's cache empty"* ]] || fail "the arm launched behind a refused remove-first: $o"
  grep -q "holds what is not one of Apple's entries" "$tmp/out/graph-cost.log" || fail "the refusal is not in the log"
  rm -rf "$af" "$tmp/elsewhere2"
  #   A folder a run left with all three entries, each holding files: the next run's remove-first empties it.
  mkdir -p "$af/com.apple.metal/16777235_434" "$af/com.apple.metalfe/NIJM6ZK7ZPU5" "$af/com.apple.gpuarchiver/g/air64_v29"
  : > "$af/com.apple.metal/16777235_434/functions.data"; : > "$af/com.apple.metal/16777235_434/functions.list"
  : > "$af/com.apple.metalfe/modules.timestamp"; : > "$af/com.apple.gpuarchiver/g/air64_v29/x"
  o="$(cost)" || fail "a left folder of Apple's three entries: $o"
  [[ "$o" == *"archive arm, before its first process: Apple's cache emptied, removed: com.apple.metal (2 files), com.apple.metalfe (1 files), com.apple.gpuarchiver (1 files)"* ]] \
    || fail "the remove-first of a left folder: $o"
  [ "$(grep -c '^apple org.palladion.graph-cost-cold held=0$' <<<"$o")" = 2 ] || fail "a half found Apple's cache full: $o"
  #   One path removes anything of Apple's cache: every rm or rmdir in the script that names the cache is inside
  #   remove_apple_folder.
  stray="$(awk '/^remove_apple_folder\(\) \{/ { inside = 1 } inside && /^}/ { inside = 0; next }
                !inside && /(^|[^a-z_])rm(dir)? / && /apple_cache|apple_id|com\.apple/' "$script")"
  [ -z "$stray" ] || fail "a removal outside remove_apple_folder: $stray"
  [ "$(grep -c 'rm -rf -- "\$n"' "$script")" = 1 ] || fail "the entries are removed in more than one place"
  pass

# 14. The launch filter keeps a name relative to "<cache dir>" whole (the binary's open-file line) and still replaces
#     an absolute path beside it; the archive and probe launches are handed the entries of Apple's cache.
  o="$(cost)" || fail "the filter's run: $o"
  want="open: <cache dir>/org.palladion.graph-cost-cold/com.apple.metal/16777235_434/functions.data beside <path>"
  [[ "$o" == *"$want"* ]] && grep -qF "$want" "$tmp/out/graph-cost.log" || fail "the binary's open-file line: $o"
  [[ "$o$(cat "$tmp/out/graph-cost.log")" != *SENTINEL* && "$o" != *"<cache dir <path>"* ]] || fail "a path leaked: $o"
  [ "$(grep -c '^apple parts com.apple.metal com.apple.metalfe com.apple.gpuarchiver$' <<<"$o")" = 8 ] \
    || fail "the cold binary's launches and the entries handed them: $o"
  pass
fi

# 15. The offline route (macOS). Check mode: the twelve modules' Metal text on SaltedCopyUnderValidation's salt,
#     compiled under the ruled flags, one set per setting, handed to the battery with its salt and settings; a refused
#     setting printed by name and failing nothing, the default one failing the run; the compiler's version line printed
#     once and no path. The tools check: a missing metal, metallib or a metal that does not run prints one line and
#     nothing is built or fails; a stand-in for xcrun outside the run's TMPDIR fails the run. Cost mode: the writer on
#     a salt of its own, the compile serial then all at once (with the job's -std), the libraries loaded from data in a
#     launch of their own on that salt, set beside the text step's time. On Linux nothing of it runs.
flags='-fmetal-math-mode=safe -fpreserve-invariance -fmetal-math-fp32-functions=fast'
if [ "$(uname -s)" = Darwin ]; then
  rm -f "$tmp/xcrun-calls"
  o="$(STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac)" || fail "check with the offline libraries: $o"
  log="$(cat "$tmp/out/graph-check.log")"
  [[ "$o" == *"handed metallibs=metallib salt=f0c0ffee settings=none, libs=none:12,"* ]] || fail "the libraries handed: $o"
  [ "$(grep -c 'Apple metal version 32023.922 (metalfe-32023.922.4)' <<<"$o")" = 1 ] || fail "the version line once: $o"
  [[ "$log" == *"Apple metal version"*"setting none (no -std): 12 metallibs"* ]] || fail "the log's offline lines: $log"
  [[ "$o$log" != *SENTINEL* && "$o$log" != *"$tmp"* ]] || fail "a path in the offline lines: $o"
  ! grep -Eq '[A-Z][A-Z0-9_]+=' <<<"$o$log" || fail "an assignment in the offline lines: $o"
  [ "$(grep -c "^metal -c $flags .*/m[0-9]*\.metal -o .*/m[0-9]*\.air$" "$tmp/xcrun-calls")" = 12 ] \
    || fail "the compile's flags: $(cat "$tmp/xcrun-calls")"
  [ "$(grep -c '^metallib .*\.air -o .*\.metallib$' "$tmp/xcrun-calls")" = 12 ] || fail "the link: $(cat "$tmp/xcrun-calls")"
  pass
  #  A version that arrives in two writes, the second after the reader has its first line, is still a metal that runs:
  #  the tools check reads its output to the end, so the writer is never ended by a closed pipe (under pipefail).
  o="$(STUB_METAL_SLOW=0.2 STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac)" \
    || fail "check with a version in two writes: $o"
  [[ "$o" == *"handed metallibs=metallib salt=f0c0ffee settings=none, libs=none:12,"* && "$o" != *"not built"* ]] \
    || fail "a version in two writes read as no metal: $o"
  pass
  rm -f "$tmp/xcrun-calls"
  o="$(SETTINGS="none metal4.1 metal4.0" STUB_REFUSE_STD=metal4.1 STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check \
       PALLADION_GATE_HOST=mac)" || fail "a refused setting failed the run: $o"
  [[ "$o" == *"settings=none,metal4.1,metal4.0, libs=none:12,metal4.1:refused,metal4.0:12,"* ]] || fail "three settings: $o"
  [[ "$o" == *"setting metal4.1 (-std=metal4.1): refused by the compiler (an empty kernel under it): <path>"*"error: invalid value 'metal4.1'"* ]] \
    || fail "the refusal's line: $o"
  [ "$(grep -c -- "^metal -c $flags -std=metal4.0 .*/m[0-9]*\.metal " "$tmp/xcrun-calls")" = 12 ] || fail "-std=metal4.0: $(cat "$tmp/xcrun-calls")"
  [[ "$o" != *"$tmp"* ]] || fail "a path in a refusal: $o"
  if o="$(STUB_REFUSE_ALL=1 STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac)"; then
    fail "a refused default setting passed: $o"; fi
  [[ "$o" == *"the offline libraries of setting none (no -std) did not build: module m"*"metal -c failed"* && "$o" != *"$tmp"* ]] \
    || fail "a refused default: $o"
  #  A setting the compiler accepts whose libraries do not build (here the link) fails the run; no tool's stdout reaches
  #  the output.
  if o="$(SETTINGS="none metal4.0" STUB_METALLIB_FAIL=1 STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac)"; then
    fail "a failed link passed: $o"; fi
  [[ "$o" == *"setting metal4.0 (-std=metal4.0) did not build: module m"*"metallib failed"* && "$o" == *"settings= libs="* ]] \
    || fail "a failed link: $o"
  o="$(STUB_XCRUN_STDOUT=1 STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" check PALLADION_GATE_HOST=mac)" || fail "tools' stdout: $o"
  [[ "$o$(cat "$tmp/out/graph-check.log")" != *SENTINEL* ]] || fail "a tool's stdout reached the output: $o"
  pass
  for lack in "STUB_XCRUN_LACKS=metallib:lacks metallib" "STUB_XCRUN_LACKS=metal metallib:lacks metal and metallib" \
              "STUB_METAL_RUNS=no:lacks a metal that runs (its --version said: error: cannot execute tool 'metal'"; do
    rm -f "$tmp/xcrun-calls"
    o="$(env "${lack%%:*}" bash -c 'STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" "$@"' _ "${clean[@]}" TMPDIR="$tmp" \
         PALLADION_GATE_HOST=mac bash "$script" check "$tmp/bin" "$tmp/out" 2>&1)" || fail "missing tools failed: $o"
    [[ "$o" == *"graph-check offline libraries: not built, this host ${lack#*:}"* && "$o" == *"handed metallibs=unset"* ]] \
      || fail "missing tools (${lack%%:*}): $o"
    ! grep -q '^metal -c' "$tmp/xcrun-calls" || fail "compiled without the tools: $(cat "$tmp/xcrun-calls")"
    [[ "$o" != *SENTINEL* ]] || fail "a path in the tools line: $o"
  done
  pass
  mkdir -p "$tmp/inner"
  if o="$(STUB_SECTIONS="metal:9:9 kosmickrisp:9:9" "${clean[@]}" TMPDIR="$tmp/inner" PALLADION_GATE_HOST=mac \
          bash "$script" check "$tmp/bin" "$tmp/out" 2>&1)"; then fail "a stand-in for xcrun outside TMPDIR passed: $o"; fi
  [[ "$o" == *"a stand-in for xcrun outside the run's TMPDIR; the offline libraries are not built"* && \
     "$o" == *"handed metallibs=unset"* ]] || fail "a stand-in outside TMPDIR: $o"
  pass
  rm -f "$tmp/xcrun-calls"
  o="$(SETTINGS=metal4.0 STUB_TEXT_MS=90 STUB_LOAD_MS=4.5 cost)" || fail "the offline arm: $o"
  ol="$(grep '^offline dir=' <<<"$o")"
  [[ "$ol" =~ ^offline\ dir=offline-serial\ libs=12\ salt=(f[0-9a-f]{7})$ ]] || fail "the load's launch: $o"
  os="${BASH_REMATCH[1]}"
  [[ "$o" == *"graph-cost metal offline compile: Apple metal version 32023.922 (metalfe-32023.922.4); metal -c $flags -std=metal4.0, then metallib, each module apart: the twelve salted modules' Metal text to 12 metallibs serially in "*" ms each), and with all twelve at once in "*" ms; salt $os"* ]] \
    || fail "the compile's line: $o"
  [[ "$o" == *"offline against text: the load from data 4.5 ms where the text-to-library step took 90 ms in this run"* ]] \
    || fail "the comparison line: $o"
  [ "$(grep -c "^metal -c $flags -std=metal4.0 .*/m[0-9]*\.metal " "$tmp/xcrun-calls")" = 24 ] || fail "serial and parallel: $(cat "$tmp/xcrun-calls")"
  [ "$(grep -o " salt=$os " <<<"$o" | wc -l | tr -d ' ')" = 1 ] || fail "the offline salt shared with another launch: $o"
  [[ "$o$(cat "$tmp/out/graph-cost.log")" != *SENTINEL* && "$o" != *"$tmp"* ]] || fail "a path in the offline arm: $o"
  pass
  o="$(STUB_XCRUN_LACKS=metal cost)" || fail "the offline arm without metal failed: $o"
  [[ "$o" == *"graph-cost metal offline arm not run: this host lacks metal"* && "$o" != *"library from data"* ]] \
    || fail "the offline arm without metal: $o"
  o="$(SETTINGS=metal4.1 STUB_REFUSE_STD=metal4.1 cost)" || fail "a refused -std failed the cost run: $o"
  [[ "$o" == *"offline arm, setting metal4.1 (-std=metal4.1): refused by the compiler (an empty kernel under it)"*"nothing compiled or loaded"* && \
     "$o" != *"graph-cost launch: library from data"* ]] || fail "a refused -std in cost mode: $o"
  if o="$(STUB_REFUSE_ALL=1 cost)"; then fail "a refused default in cost mode passed: $o"; fi
  [[ "$o" == *"the offline arm's libraries, setting none (no -std), did not build: module m"* ]] || fail "a refused default in cost mode: $o"
  if o="$(SETTINGS=metal4.0 STUB_METALLIB_FAIL=1 cost)"; then fail "a failed link in cost mode passed: $o"; fi
  [[ "$o" == *"the offline arm's libraries, setting metal4.0 (-std=metal4.0), did not build"*"metallib failed"* ]] \
    || fail "a failed link in cost mode: $o"
  o="$(STUB_XCRUN_STDOUT=1 cost)" || fail "tools' stdout in cost mode: $o"
  [[ "$o$(cat "$tmp/out/graph-cost.log")" != *SENTINEL* ]] || fail "a tool's stdout reached the cost output: $o"
  if o="$(STUB_WRITER=exit cost)"; then fail "a writer exiting non-zero passed: $o"; fi
  [[ "$o" == *"the binary's writer did not write the twelve modules' Metal text"* ]] || fail "a writer exiting non-zero: $o"
  if o="$(STUB_WRITER=short cost)"; then fail "a short writer passed: $o"; fi
  [[ "$o" == *"the binary's writer did not write the twelve modules' Metal text"* && "$o" != *"$tmp"* ]] || fail "a short writer: $o"
  pass
else
  o="$(STUB_SECTIONS="vulkan:9:9" check PALLADION_GATE_HOST=l4)" || fail "l4 check: $o"
  [[ "$o" == *"handed metallibs=unset"* && "$o" != *"offline libraries"* ]] || fail "offline libraries on Linux: $o"
  o="$(cost)" || fail "cost on Linux: $o"
  [[ "$o" != *offline* && ! -e "$tmp/xcrun-calls" ]] || fail "the offline arm on Linux: $o"
  pass
fi

# run_stamp_gaps.sh (the job graph-cost-stamp-gaps): inside the measurement lock it refuses (75, the binary not
# started) on a one-minute load of 4 or more, a Runner.Worker or a CI VM, and its patterns do not match a command line
# that merely carries them; quiet, it runs the binary unvalidated on GraphCost.StampGaps alone, and fails a skip and a
# "not a measurement". Stand-ins: sysctl and pgrep on PATH (pgrep matches its last argument as an extended regex
# against STUB_PROCS's lines), tools/measure (PLD_MEASURE, inside TMPDIR) and the binary.
sgd="$tmp/stampgaps"; mkdir -p "$sgd/path"
printf '#!/usr/bin/env bash\necho "{ ${STUB_LOAD:-1.50} 1.00 1.00 }"\n' > "$sgd/path/sysctl"
printf '#!/usr/bin/env bash\nprintf "%%s\\n" "${STUB_PROCS-}" | grep -Eq -- "${@: -1}"\n' > "$sgd/path/pgrep"
printf '#!/usr/bin/env bash\necho "measure: locked"\nexec "$@"\n' > "$tmp/measure"
cat > "$sgd/bin" <<'R'
#!/usr/bin/env bash
echo "ran $* novalidation=${PALLADION_GPU_NO_VALIDATION-unset} cost=${PALLADION_GRAPH_COST-unset} require=${PALLADION_REQUIRE_GPU-unset} mtl=${MTL_DEBUG_LAYER-unset} gtest=${GTEST_FILTER-unset}"
: > "$TMPDIR/gq-ran"
[ "${STUB_SG-}" = notmeasured ] && echo "stampgaps: not a measurement (the device validates)"
echo "stampgaps chain=short repeat=1 warmup=0 index=0 serial=1 commit=1 rec_stamp=0 bracket_ns=9000"
if [ "${STUB_SG-}" = skip ]; then echo "[  SKIPPED ] GraphCost.StampGaps (0 ms)"; else echo "[       OK ] GraphCost.StampGaps (5 ms)"; fi
[ "${STUB_SG-}" = nonl ] && printf 'stampgaps a line cut short'
# tee creates the log when it opens it, so once the file exists tee holds a descriptor that still writes after the chmod
# (the wait is bounded, 120 s: a host loaded in the hundreds can take seconds to start tee)
if [ "${STUB_SG-}" = readonly ]; then
  for _ in $(seq 2400); do [ -e "$PALLADION_GPU_ARTIFACTS/stamp-gaps.log" ] && break; sleep 0.05; done
  chmod 444 "$PALLADION_GPU_ARTIFACTS/stamp-gaps.log" || { echo "stand-in: stamp-gaps.log never appeared" >&2; exit 3; }
fi
exit 0
R
# The GPU-quiet guard's host (gpu_quiet.sh, PLD_GPU_QUIET_HOST), in the shapes the real reads print: a process table as
# `ps -axo pid=,ppid=,comm=` (comm is argv[0], or a parenthesized short name where ps cannot read the arguments) and the
# executables as `lsof -n -d txt -Fpn` (p, f and n lines, the executable a process's first n, a library after it; none
# for a process lsof cannot read), built around the script's pid (an ancestor that is a Palladion binary, a child and a
# grandchild that are: all the job's own), plus the foreign processes STUB_GQ_BEFORE and STUB_GQ_AFTER name by pid
# (after: once the binary has run, $TMPDIR/gq-ran); ioreg's utilization,
# one sample a call from STUB_GQ_UTIL (default all 0; STUB_GQ_UTIL_AFTER after) beside a second accelerator at 1 (a
# sample is the larger);
# its clients (STUB_GQ_CLIENT_AFTER added after); mark.sh's line with STUB_GQ_APPS (SELF is the script's pid), or
# without nvidia-smi under STUB_GQ_MARK=nosmi; an NVIDIA device present under STUB_GQ_NVIDIA=1. A utilization sample `-`
# is an ioreg read with no "Device Utilization %" at all.
#   900010 palladiond in $tmp/rt     900011 palladiond in /tmp/palladion-0     900012 palladiond, no --socket
#   900013 ps's `(palladiond)` alone (no lsof entry, no arguments)
#   900020 graph-check under a Palladion build tree, its argv[0] `node`     900021 a pld_ binary, under a home directory
#   900022 a binary under another project's build tree (never Palladion's)
#   900023 python3 whose argv[0] names a Palladion graph-check (argv is never matched)
mkdir -p "$tmp/ck/build/release/bin" "$tmp/other/build/release/bin"
echo 'CMAKE_PROJECT_NAME:STATIC=Palladion' > "$tmp/ck/build/release/CMakeCache.txt"
echo 'CMAKE_PROJECT_NAME:STATIC=Other' > "$tmp/other/build/release/CMakeCache.txt"
cat > "$tmp/gq-host" <<'R'
#!/usr/bin/env bash
after=0; [ -e "$TMPDIR/gq-ran" ] && after=1
case "$1" in
  os) echo "${STUB_GQ_OS:-Darwin}" ;;
  procs|exes)
    self="$2" t="$TMPDIR" b="$TMPDIR/ck/build/release/bin"
    # pid ppid comm exe (- where lsof has none)
    rows="    1 0 /sbin/launchd -
800001 1 palladion $b/palladion
$self 800001 bash /bin/bash
800002 $self ./graph-check $b/graph-check
800003 800002 /opt/x/pld_child -
800004 1 /usr/sbin/unrelated /usr/sbin/unrelated"
    for p in $([ "$after" = 1 ] && echo "${STUB_GQ_AFTER-}" || echo "${STUB_GQ_BEFORE-}"); do
      case "$p" in
        900010|900011|900012) rows+=$'\n'"$p 1 palladiond $b/palladiond" ;;
        900013) rows+=$'\n'"$p 1 (palladiond) -" ;;
        900020) rows+=$'\n'"$p 1 node $b/graph-check" ;;
        900021) rows+=$'\n'"$p 1 pld_frame_test /home/builder/x/bin/pld_frame_test" ;;
        900022) rows+=$'\n'"$p 1 tool $t/other/build/release/bin/tool" ;;
        900023) rows+=$'\n'"$p 1 $b/graph-check /usr/bin/python3" ;;
      esac
    done
    if [ "$1" = procs ]; then
      echo "$self" > "$TMPDIR/gq-self"  # for mark's SELF: every read takes the table before mark.sh's line
      while read -r p q c e; do printf '%5s %5s %s\n' "$p" "$q" "$c"; done <<< "$rows"
    else  # STUB_GQ_LSOF (before) and STUB_GQ_LSOF_AFTER: fail (exit 1, no records), missing (127)
      case "$([ "$after" = 1 ] && echo "${STUB_GQ_LSOF_AFTER-}" || echo "${STUB_GQ_LSOF-}")" in
        fail) echo "lsof: WARNING: can't stat() something" >&2; exit 1 ;;
        missing) exit 127 ;;
      esac
      while read -r p q c e; do
        if [ "$e" != - ]; then printf 'p%s\nftxt\nn%s\nftxt\nn/usr/lib/dyld\n' "$p" "$e"; fi
      done <<< "$rows"
    fi
    exit 0 ;;
  args)
    case "$2" in
      900010) printf '%s\n' "$TMPDIR/ck/build/release/bin/palladiond" --socket "$TMPDIR/rt/palladiond-ab.sock" --detach ;;
      900011) printf '%s\n' "$TMPDIR/ck/build/release/bin/palladiond" --socket=/tmp/palladion-0/palladiond-ab.sock ;;
      *) echo palladiond ;;
    esac ;;
  media-cpu) if [ "$after" = 1 ]; then echo 187.3; else echo 205.0; fi ;;
  ioreg-util)
    if [ "$after" = 1 ]; then u="${STUB_GQ_UTIL_AFTER:-0}";
    elif [ -e "$TMPDIR/gq-validated" ]; then u="${STUB_GQ_UTIL_LAUNCH:-0}"; else
      i=$(($(cat "$TMPDIR/gq-util" 2>/dev/null || echo 0) + 1)); echo "$i" > "$TMPDIR/gq-util"
      set -- ${STUB_GQ_UTIL:-0 0 0 0 0}; u="${!i}"; fi
    if [ "$u" = - ]; then echo '  | "PerformanceStatistics" = {"Tiler Utilization %"=2,"Alloc system memory"=9}'; exit 0; fi
    echo '  | "PerformanceStatistics" = {"Tiler Utilization %"=2,"Device Utilization %"=1,"Alloc system memory"=9}'
    echo "  | \"PerformanceStatistics\" = {\"Renderer Utilization %\"=2,\"Device Utilization %\"=$u,\"SplitSceneCount\"=0}" ;;
  ioreg-clients)
    echo '    | "IOUserClientCreator" = "pid 30528, WindowServer"'
    [ "$after" = 1 ] && [ -n "${STUB_GQ_CLIENT_AFTER-}" ] && echo "    | \"IOUserClientCreator\" = \"$STUB_GQ_CLIENT_AFTER\""
    [ "$after" = 1 ] || echo '    | "IOUserClientCreator" = "pid 4100, Finder"' ;;
  mark) if [ "${STUB_GQ_MARK-}" = nosmi ]; then echo "2026-12-15T00:00:00Z up 9 load 0.10 0.10 0.10 cpus 8 gpu -"; else
          echo "2026-12-15T00:00:00Z up 9 load 0.10 0.10 0.10 cpus 8 gpu 0+120 apps ${STUB_GQ_APPS:-none}" | sed "s/SELF/$(cat "$TMPDIR/gq-self")/g"; fi ;;
  nvidia-device) [ "${STUB_GQ_NVIDIA-}" = 1 ] ;;
esac
R
chmod +x "$sgd/path/sysctl" "$sgd/path/pgrep" "$tmp/measure" "$sgd/bin" "$tmp/gq-host"
gq=(PLD_GPU_QUIET_HOST="$tmp/gq-host" PLD_GPU_QUIET_SAMPLE_GAP=0)
sg() { rm -rf "$sgd/out" "$tmp"/gq-ran "$tmp"/gq-util "$tmp"/gq-validated; "${clean[@]}" TMPDIR="$tmp" PATH="$sgd/path:$PATH" PLD_MEASURE="$tmp/measure" \
       MTL_DEBUG_LAYER=1 GTEST_FILTER='*' "${gq[@]}" "$@" bash "$here/run_stamp_gaps.sh" "$sgd/bin" "$sgd/out" 2>&1; }
o="$(sg)" || fail "a quiet stamp-gaps run: $o"
[[ "$o" == *"measure: locked"*"quiet: one-minute load 1.50"*"ran --gtest_filter=GraphCost.StampGaps novalidation=1 cost=1 require=1 mtl=unset gtest=unset"*"1 stampgaps lines"* ]] \
  || fail "a quiet stamp-gaps run: $o"; pass
rc=0; o="$(sg STUB_LOAD=4.00 PLD_STAMPGAPS_LOAD_WAIT=0)" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: one-minute load 4.00"* && "$o" != *"ran "* ]] || fail "a load of 4: $rc $o"; pass
rc=0; o="$(sg STUB_PROCS='/opt/actions-runner/bin/Runner.Worker spawnclient 1 2')" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: another project's CI job"* && "$o" != *"ran "* ]] || fail "a Runner.Worker: $rc $o"; pass
rc=0; o="$(sg STUB_PROCS='tart run ci-macos-vm --no-graphics')" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: a CI VM"* && "$o" != *"ran "* ]] || fail "a CI VM: $rc $o"; pass
o="$(sg STUB_PROCS="bash -c pgrep -f 'tart [r]un' && pgrep -f 'Runner[.]Worker'")" || fail "a line carrying the patterns: $o"
[[ "$o" == *"ran --gtest_filter=GraphCost.StampGaps"* ]] || fail "a line carrying the patterns refused: $o"; pass
if o="$(sg STUB_SG=skip)"; then fail "a skipped StampGaps passed: $o"; fi
[[ "$o" == *"GraphCost.StampGaps did not pass"* ]] || fail "a skip: $o"; pass
if o="$(sg STUB_SG=notmeasured)"; then fail "a validated StampGaps passed: $o"; fi
[[ "$o" == *"not a measurement"* ]] || fail "not a measurement: $o"; pass

# Another lane with its own filter, outside the graph directory: consume an immutable compressed sweep.
mkdir -p "$tmp/lane/calibration"
lane="$tmp/lane"
cat > "$lane/check" <<'R'
#!/usr/bin/env bash
[ "$1" = "--gtest_filter=AnotherLane.Measure" ] && [ "$PALLADION_GPU_NO_VALIDATION" = 1 ] || exit 1
: > "$TMPDIR/gq-ran"
echo "chain" >> "$PALLADION_CALIBRATION_ARTIFACT"
if [ "$STUB_CHAIN" = fail ]; then exit 1; fi
echo "[       OK ] AnotherLane.Measure (4 ms)"
R
cat > "$lane/graph-calibrate-refit" <<'R'
#!/usr/bin/env bash
case "$1" in
  --status)
    grep -q '^done$' "$2" && exit 0
    grep -q '^owed$' "$2" && exit 6
    exit 4 ;;
  --guard-clear-chain)
    if [ "$2" = --refusal-only ]; then echo negative >> "$3"; else echo done >> "$2"; fi ;;
  *) exit 2 ;;
esac
R
chmod +x "$lane/check" "$lane/graph-calibrate-refit"
chain_run() {
  rm -f "$tmp/gq-ran"
  printf '%s\n' "$1" | gzip -9n > "$lane/calibration/row.id.points.txt.gz"
  shift
  (cd "$lane" && env TMPDIR="$tmp" PATH="$sgd/path:$PATH" PLD_MEASURE="$tmp/measure" "${gq[@]}" "$@" \
    bash "$here/run_calibrate_chain.sh" "$lane/check" AnotherLane.Measure "$lane/calibration/row.id.points.txt.gz" "$lane/out") 2>&1
}
chain_copy="$lane/out/row.id.points.txt"
if o="$(chain_run pending)"; then fail "pending sweep admitted: $o"; fi
[ ! -e "$tmp/gq-ran" ] || fail "measured before checking standing"
o="$(chain_run owed)" || fail "chain did not run: $o"
[[ "$o" == *"measure: locked"*"gpu-quiet before: quiet"*"AnotherLane.Measure"*"gpu-quiet after: quiet"* &&
   "$(cat "$chain_copy")" = $'owed\nchain\ndone' && "$(gzip -dc "$lane/calibration/row.id.points.txt.gz")" = owed ]] ||
  fail "wrong lock/guard/copy: $o"; pass
if o="$(chain_run owed STUB_CHAIN=fail)"; then fail "failed chain passed"; fi
[[ "$(tail -1 "$chain_copy")" = negative ]] || fail "missing negative receipt: $o"
if o="$(chain_run owed STUB_GQ_AFTER=900011)"; then fail "guard-refused chain passed"; fi
[[ "$(tail -1 "$chain_copy")" == "refused when=after rule=R1 "* ]] || fail "missing guard veto: $o"
if o="$(chain_run owed STUB_GQ_BEFORE=900011)"; then fail "guard-busy chain passed"; fi
[ ! -e "$tmp/gq-ran" ] || fail "measured before guard cleared"; pass

# run_calibrate_filter.sh (the job graph-cost-calibrate-filter): the same quiet checks inside the lock; quiet, it runs
# the binary unvalidated on GraphCost.CalibrateFilter alone, and fails a skip, a "not a measurement" and a missing or
# incomplete artifact.
cat > "$sgd/cbin" <<'R'
#!/usr/bin/env bash
echo "ran $* novalidation=${PALLADION_GPU_NO_VALIDATION-unset} cost=${PALLADION_GRAPH_COST-unset} require=${PALLADION_REQUIRE_GPU-unset} mtl=${MTL_DEBUG_LAYER-unset} gtest=${GTEST_FILTER-unset}"
if [ -z "${PALLADION_GPU_NO_VALIDATION-}" ]; then
  : > "$TMPDIR/gq-validated"
  echo "calibrate-filter device class=apple_tile validation=on timestamps=yes run=test"
  if [ "${STUB_CF-}" = badvalidation ]; then exit 1; fi
  echo "[       OK ] GraphCost.CalibrateFilter (5 ms)"
  exit 0
fi
: > "$TMPDIR/gq-ran"
if [ "${PLD_CALIBRATE_PREFLIGHT-}" = 1 ]; then
  echo "calibrate-filter preflight verdict=work-spread"
  echo "[       OK ] GraphCost.CalibrateFilter (5 ms)"
  exit 0
fi
[ "${STUB_CF-}" = notmeasured ] && echo "calibrate-filter: not a measurement (the device validates)"
echo "calibrate-filter point shape=grow.1920x16.r1 growing=1 radius=1 width=1920 rows=16 chunks=4 pass=0 median_ps=9000"
[ "${STUB_CF-}" = noartifact ] || printf 'palladion-calibration-artifact 2\npoint index=0\n%s\n' \
  "$([ "${STUB_CF-}" = incomplete ] || echo 'end points=1')" > "$PALLADION_GPU_ARTIFACTS/calibrate-filter-points.txt"
if [ "${STUB_CF-}" = readonly ]; then  # a complete artifact that reads (its one spec's hash is its fields'), made unwritable
  printf 'palladion-calibration-artifact 2\nrun run_id=r device_class=na\nspec name=fit hash=00e719a2db6babb1 terms=fixed dispatches=1 headroom=1 run_id=r device_class=na min_passes=1\nend points=0\n' \
    > "$PALLADION_GPU_ARTIFACTS/calibrate-filter-points.txt"
  chmod 444 "$PALLADION_GPU_ARTIFACTS/calibrate-filter-points.txt"
fi
[ "${STUB_CF-}" = note ] && printf '# note a short write' >> "$PALLADION_GPU_ARTIFACTS/calibrate-filter-points.txt"
if [ "${STUB_CF-}" = skip ]; then echo "[  SKIPPED ] GraphCost.CalibrateFilter (0 ms)"; else echo "[       OK ] GraphCost.CalibrateFilter (5 ms)"; fi
case "$STUB_CF" in negative|passedfail) exit 1 ;; esac
R
cat > "$sgd/graph-calibrate-refit" <<'R'
#!/usr/bin/env bash
[ "$1" = --guard-clear ] || exit 2
if [ "$2" = --refusal-only ]; then
  echo "stub refusal-only"
  [ "$STUB_CF" = negative ] || exit 2
  shift
fi
[ "$2" = "$(dirname "$0")/out/calibrate-filter-points.txt" ] || exit 2
echo "stub guard-clear"
[ "$STUB_CF" != clearfail ]
R
chmod +x "$sgd/cbin" "$sgd/graph-calibrate-refit"
cfr() { rm -rf "$sgd/out" "$tmp"/gq-ran "$tmp"/gq-util "$tmp"/gq-validated; "${clean[@]}" TMPDIR="$tmp" PATH="$sgd/path:$PATH" PLD_MEASURE="$tmp/measure" \
        MTL_DEBUG_LAYER=1 GTEST_FILTER='*' "${gq[@]}" "$@" bash "$here/run_calibrate_filter.sh" "$sgd/cbin" "$sgd/out" 2>&1; }
o="$(cfr)" || fail "a quiet calibrate-filter run: $o"
[[ "$o" == *"gpu-quiet after: quiet"*"stub guard-clear"* ]] || fail "clear only after the after-read: $o"; pass
if cfr STUB_CF=clearfail > /dev/null; then fail "failed guard-clear passed"; fi
[[ "$o" == *"measure: locked"*"quiet: one-minute load 1.50"*"ran --gtest_filter=GraphCost.CalibrateFilter novalidation=1 cost=1 require=1 mtl=unset gtest=unset"*"artifact calibrate-filter-points.txt, 1 points, complete"*"1 calibrate-filter points"* ]] \
  || fail "a quiet calibrate-filter run: $o"; pass
[[ "$o" == *"mediaanalysisd cpu 205.0 %"*"novalidation=unset"*"novalidation=1"*"mediaanalysisd cpu 187.3 %"* ]] ||
  fail "high mediaanalysisd CPU is logged, validation precedes measurement: $o"; pass
if o="$(cfr STUB_CF=badvalidation)"; then fail "failed validation passed: $o"; fi
[[ "$o" == *"novalidation=unset"* && "$o" != *"novalidation=1"* ]] || fail "timed despite validation failure: $o"; pass
for kind in negative passedfail; do
  if o="$(cfr STUB_CF="$kind")"; then fail "failed job passed: $kind $o"; fi
  [[ "$o" == *"gpu-quiet after: quiet"*"stub refusal-only"*"binary exited 1"* ]] || fail "no refusal-only: $o"
  if [ "$kind" = negative ]; then
    [[ "$o" == *"stub guard-clear"* ]] || fail "refusal not cleared: $o"
  else
    [[ "$o" != *"stub guard-clear"* ]] || fail "passing verdict on failed job cleared: $o"
  fi
  pass
done
for probe in 0 1; do
  rc=0; o="$(cfr PLD_CALIBRATE_PREFLIGHT=$probe STUB_GQ_UTIL_LAUNCH=92)" || rc=$?
  [[ "$rc" = 75 && "$o" == *"novalidation=unset"*"gpu-quiet before: device utilization sample 5: 92"* &&
     "$o" != *"novalidation=1"* ]] || fail "GPU became busy during validation, probe=$probe: $rc $o"; pass
done
o="$(cfr PLD_CALIBRATE_PREFLIGHT=1)" || fail "preflight-only failure on verdict: $o"
[[ "$o" == *"novalidation=unset"*"novalidation=1"*"verdict=work-spread"* && "$o" != *"calibrate-filter point "* &&
   ! -e "$sgd/out/calibrate-filter-points.txt" ]] || fail "preflight-only: $o"; pass
for a in noartifact incomplete; do
  if o="$(cfr STUB_CF=$a)"; then fail "a CalibrateFilter run with an artifact $a passed: $o"; fi
  [[ "$o" == *"the artifact calibrate-filter-points.txt is "*"no complete artifact"* ]] || fail "an artifact $a: $o"; pass
done
# A reused output directory: an earlier run's complete artifact is removed inside the lock before the binary starts.
rm -rf "$sgd/out"; mkdir -p "$sgd/out"; printf 'palladion-calibration-artifact 2\nend points=0\n' > "$sgd/out/calibrate-filter-points.txt"
if o="$("${clean[@]}" TMPDIR="$tmp" PATH="$sgd/path:$PATH" PLD_MEASURE="$tmp/measure" STUB_CF=noartifact "${gq[@]}" \
         bash "$here/run_calibrate_filter.sh" "$sgd/cbin" "$sgd/out" 2>&1)"; then fail "a stale artifact passed: $o"; fi
[[ "$o" == *"the artifact calibrate-filter-points.txt is missing"* ]] || fail "a stale artifact: $o"; pass
rc=0; o="$(cfr STUB_LOAD=4.00 PLD_CALIBRATE_LOAD_WAIT=0)" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: one-minute load 4.00"* && "$o" != *"ran "* ]] || fail "calibrate-filter at a load of 4: $rc $o"; pass
rc=0; o="$(cfr STUB_PROCS='tart run ci-macos-vm --no-graphics')" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: a CI VM"* && "$o" != *"ran "* ]] || fail "calibrate-filter beside a CI VM: $rc $o"; pass
if o="$(cfr STUB_CF=skip)"; then fail "a skipped CalibrateFilter passed: $o"; fi
[[ "$o" == *"GraphCost.CalibrateFilter did not pass"* ]] || fail "a calibrate-filter skip: $o"; pass
if o="$(cfr STUB_CF=notmeasured)"; then fail "a validated CalibrateFilter passed: $o"; fi
[[ "$o" == *"not a measurement"* ]] || fail "calibrate-filter not a measurement: $o"; pass

# The GPU-quiet guard (gpu_quiet.sh), sourced by both timed scripts. A quiet run reads BEFORE (five utilization samples,
# then the process table) and AFTER, every item a line; the job's own processes (its ancestor, child and grandchild,
# Palladion binaries all) and a non-Palladion build tree's binary are not refused.
ttmp="$(gpu_quiet_path <<< "$tmp")"  # the test's directory as the guard prints it (a home directory as ~)
o="$(cfr)" || fail "a quiet guarded run: $o"
[[ "$o" == *"gpu-quiet before: device utilization sample 1: 1"*"sample 5: 1"*"gpu-quiet before: processes 6, the job's own 5"* &&
   "$o" == *"gpu-quiet before: palladion binary pid 800001 the job's own: $ttmp/ck/build/release/bin/palladion"* &&
   "$o" == *"gpu-quiet before: palladion binary pid 800002 the job's own"* && "$o" == *"pid 800003 the job's own: /opt/x/pld_child"* &&
   "$o" == *"gpu-quiet before: device utilization 1 % (the median of 1 1 1 1 1)"* && "$o" == *"gpu-quiet before: gpu client pid 4100, Finder"* &&
   "$o" == *"gpu-quiet before: quiet"*"ran --gtest_filter"*"gpu-quiet after: device utilization sample 1: 1"*"gpu-quiet after: quiet"* &&
   "$o" != *"sample 2"*"ran --gtest"*"after: device utilization sample 2"* && "$o" != *unrelated* ]] || fail "a quiet guarded run: $o"; pass
o="$(cfr STUB_GQ_BEFORE=900022 STUB_GQ_AFTER=900022)" || fail "another project's build tree: $o"; pass

# R1 before: a foreign palladiond refuses (75, nothing measured), reported as R1 though a foreign binary (R2) runs too.
rc=0; o="$(cfr STUB_GQ_BEFORE='900020 900011')" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R1: palladiond pid 900011 ($ttmp/ck/build/release/bin/palladiond, runtime directory /tmp/palladion-0)"* &&
   "$o" == *"gpu-quiet before: palladiond pid 900011 foreign"* && "$o" == *"gpu-quiet before: palladion binary pid 900020 foreign"* &&
   "$o" == *"nothing was measured"* && "$o" != *"ran "* ]] || fail "R1 before: $rc $o"; pass
# The job's own daemon: its runtime directory is the job's PALLADION_RUNTIME_DIR, or its pid the one the script started.
o="$(cfr STUB_GQ_BEFORE=900010 STUB_GQ_AFTER=900010 PALLADION_RUNTIME_DIR="$tmp/rt/")" || fail "the job's own daemon: $o"
[[ "$o" == *"palladiond pid 900010 the job's own"*"runtime directory $ttmp/rt"* ]] || fail "the job's own daemon: $o"; pass
rc=0; o="$(cfr STUB_GQ_BEFORE=900010 PALLADION_RUNTIME_DIR="$tmp/rt2")" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R1: palladiond pid 900010"* ]] || fail "another runtime directory: $rc $o"; pass
o="$(cfr STUB_GQ_BEFORE=900012 STUB_GQ_AFTER=900012 gpu_quiet_daemon_pid=900012)" || fail "the daemon the script started: $o"; pass

# R1 from ps's parenthesized short name where lsof gives no executable; R2 from the executable, never argv[0].
rc=0; o="$(cfr STUB_GQ_BEFORE=900013)" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R1: palladiond pid 900013 ((palladiond), runtime directory unknown)"* ]] \
  || fail "R1 from ps's short name: $rc $o"; pass
o="$(cfr STUB_GQ_BEFORE=900023 STUB_GQ_AFTER=900023)" || fail "an argv[0] naming a Palladion binary: $o"; pass

# A scan that worked but omits processes (800003 and the like: lsof cannot read them) keeps ps's name for those; a scan
# that failed, or no lsof, refuses as R1 before (75) and after (1).
rc=0; o="$(cfr STUB_GQ_LSOF=fail)" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R1: the process table did not read (lsof: exit 1, no p/n records)"* && "$o" != *"ran "* ]] \
  || fail "a failed lsof before: $rc $o"; pass
rc=0; o="$(cfr STUB_GQ_LSOF=missing)" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R1: the process table did not read (lsof: not found)"* ]] || fail "no lsof: $rc $o"; pass
rc=0; o="$(cfr STUB_GQ_LSOF_AFTER=fail)" || rc=$?
[[ "$rc" = 1 && "$o" == *"refused: gpu-quiet after: R1: the process table did not read (lsof: exit 1, no p/n records)"* &&
   "$(tail -1 "$sgd/out/calibrate-filter-points.txt")" == "refused when=after rule=R1 found=the%20process%20table%20did%20not%20read%20(lsof%3A%20exit%201%2C%20no%20p/n%20records)" ]] \
  || fail "a failed lsof after: $rc $o"; pass

# R1 after: the measurement is void (1, never 75) and the artifact is marked refused (calibrate_io.h's version 2).
rc=0; o="$(cfr STUB_GQ_AFTER=900011)" || rc=$?
[[ "$rc" = 1 && "$o" != *"stub guard-clear"* && "$o" == *"ran --gtest_filter"*"refused: gpu-quiet after: R1: palladiond pid 900011"* &&
   "$(tail -1 "$sgd/out/calibrate-filter-points.txt")" == "refused when=after rule=R1 found=palladiond%20pid%20900011%20($(gpu_quiet_pct "$ttmp")/ck/build/release/bin/palladiond%2C%20runtime%20directory%20/tmp/palladion-0)" ]] \
  || fail "R1 after: $rc $o $(tail -1 "$sgd/out/calibrate-filter-points.txt")"; pass

# R2 before: a Palladion binary under a build tree (its executable, never its argv).
rc=0; o="$(cfr STUB_GQ_BEFORE=900020)" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R2: pid 900020 $ttmp/ck/build/release/bin/graph-check"* && "$o" != *"ran "* ]] \
  || fail "R2 before: $rc $o"; pass
# R2 after: a binary by its name, under a home directory the log shows as ~.
rc=0; o="$(cfr STUB_GQ_AFTER=900021)" || rc=$?
[[ "$rc" = 1 && "$o" == *"refused: gpu-quiet after: R2: pid 900021 ~/x/bin/pld_frame_test"* && "$o" != *builder* &&
   "$(tail -1 "$sgd/out/calibrate-filter-points.txt")" == "refused when=after rule=R2 found=pid%20900021%20~/x/bin/pld_frame_test" ]] \
  || fail "R2 after: $rc $o"; pass
# A last line left without its newline (a `# note` cut short) does not swallow the refused record.
rc=0; o="$(cfr STUB_GQ_AFTER=900021 STUB_CF=note)" || rc=$?
[[ "$rc" = 1 && "$(tail -2 "$sgd/out/calibrate-filter-points.txt" | head -1)" == "# note a short write" &&
   "$(tail -1 "$sgd/out/calibrate-filter-points.txt")" == "refused when=after rule=R2 found=pid%20900021%20~/x/bin/pld_frame_test" ]] \
  || fail "a refusal after an unterminated note: $rc $o $(cat "$sgd/out/calibrate-filter-points.txt")"; pass
# An append that fails (the artifact unwritable here, a full disk on the mini) leaves no artifact that can be fitted:
# the complete one is removed, under any name, and the diagnostic is printed all the same.
if [ "$(id -u)" != 0 ]; then  # root writes a read-only file
  rc=0; o="$(cfr STUB_GQ_AFTER=900021 STUB_CF=readonly)" || rc=$?
  [[ "$rc" = 1 && "$o" == *"refused: gpu-quiet after: R2: pid 900021"* && -z "$(ls "$sgd/out" | grep calibrate-filter-points)" &&
     "$o" == *"the artifact was removed: it could not be marked refused"* ]] \
    || fail "a refused line that does not append: $rc $o $(ls "$sgd/out")"; pass
fi
# A run whose binary wrote no artifact is void all the same.
rc=0; o="$(cfr STUB_GQ_AFTER=900021 STUB_CF=noartifact)" || rc=$?
[[ "$rc" = 1 && "$o" == *"refused: gpu-quiet after: R2"* && ! -e "$sgd/out/calibrate-filter-points.txt" ]] || fail "R2 after, no artifact: $rc $o"; pass

# R3 before, macOS: the median of five samples above 5 refuses; a stale first sample alone does not.
o="$(cfr STUB_GQ_UTIL='71 0 0 0 0')" || fail "a stale first sample: $o"
[[ "$o" == *"sample 1: 71"*"device utilization 1 % (the median of 71 1 1 1 1)"*"ran --gtest"* ]] || fail "a stale first sample: $o"; pass
rc=0; o="$(cfr STUB_GQ_UTIL='9 40 7 3 6')" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R3: Device Utilization % 7, above 5"* && "$o" != *"ran "* ]] || fail "R3 before: $rc $o"; pass
# ... and AFTER logs it, refusing nothing; L1 logs the clients AFTER added and removed.
o="$(cfr STUB_GQ_UTIL_AFTER=90 STUB_GQ_CLIENT_AFTER='pid 777, palladiond')" || fail "R3 after: $o"
[[ "$o" == *"gpu-quiet after: R3 (logged, not refused after): Device Utilization % 90, above 5"* &&
   "$o" == *"gpu-quiet after: gpu client added pid 777, palladiond"* && "$o" == *"gpu-quiet after: gpu client removed pid 4100, Finder"* ]] \
  || fail "R3 after: $o"; pass
# R3 before, Linux: a compute application on mark.sh's list that is not the job's own refuses; the job's own does not.
o="$(cfr STUB_GQ_OS=Linux STUB_GQ_APPS='SELF:bash:10')" || fail "the job's own compute app: $o"
[[ "$o" == *"gpu-quiet before: compute app "*":bash:10 the job's own"* && "$o" != *"utilization"* ]] || fail "the job's own compute app: $o"; pass
rc=0; o="$(cfr STUB_GQ_OS=Linux STUB_GQ_APPS='SELF:bash:10+4321:render:300')" || rc=$?
[[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R3: compute app pid 4321 (render:300)"* && "$o" != *"ran "* ]] || fail "R3 before, Linux: $rc $o"; pass
# R3 before, Linux: with an NVIDIA device present, an app list that does not read (nvidia-smi missing or failing)
# refuses; with none, it is logged and refuses nothing.
for m in 'STUB_GQ_MARK=nosmi' 'STUB_GQ_APPS=?'; do
  rc=0; o="$(cfr STUB_GQ_OS=Linux STUB_GQ_NVIDIA=1 "$m")" || rc=$?
  [[ "$rc" = 75 && "$o" == *"refused: gpu-quiet before: R3: the GPU's app list did not read"* && "$o" != *"ran "* ]] \
    || fail "an unread app list beside an NVIDIA device ($m): $rc $o"; pass
done
o="$(cfr STUB_GQ_OS=Linux STUB_GQ_MARK=nosmi)" || fail "no NVIDIA device and no nvidia-smi: $o"
[[ "$o" == *"gpu-quiet before: compute apps: no nvidia-smi"*"ran --gtest"* ]] || fail "no NVIDIA device and no nvidia-smi: $o"; pass
# R3 before, macOS: the median is claimed only over five samples that read; one with no Device Utilization refuses,
# never reads as a quiet GPU. AFTER's sample missing is logged.
rc=0; o="$(cfr STUB_GQ_UTIL='0 0 - 0 0')" || rc=$?
[[ "$rc" = 75 && "$o" == *"sample 3: none reported"*"refused: gpu-quiet before: R3: the GPU's utilization did not read"* &&
   "$o" != *"ran "* ]] || fail "utilization unread: $rc $o"; pass
o="$(cfr STUB_GQ_UTIL_AFTER=-)" || fail "AFTER's utilization unread: $o"
[[ "$o" == *"ran --gtest"*"gpu-quiet after: device utilization: none reported"* ]] || fail "AFTER's utilization unread: $o"; pass

# run_stamp_gaps.sh sources the same guard: a refusal before (75) and after (1).
rc=0; o="$(sg STUB_GQ_BEFORE=900011)" || rc=$?
[[ "$rc" = 75 && "$o" == *"run_stamp_gaps.sh: refused: gpu-quiet before: R1: palladiond pid 900011"* && "$o" != *"ran "* ]] || fail "stamp-gaps R1 before: $rc $o"; pass
rc=0; o="$(sg STUB_GQ_AFTER=900020)" || rc=$?
[[ "$rc" = 1 && "$o" == *"run_stamp_gaps.sh: refused: gpu-quiet after: R2: pid 900020"* &&
   "$(tail -1 "$sgd/out/stamp-gaps.log")" == "refused: gpu-quiet after: R2: pid 900020 $ttmp/ck/build/release/bin/graph-check" ]] \
  || fail "stamp-gaps R2 after: $rc $o"; pass
# Its refusal is a line of its own after a last line cut short; a log it cannot append to is renamed
# stamp-gaps.refused.log (evidence, never fitted).
rc=0; o="$(sg STUB_GQ_AFTER=900020 STUB_SG=nonl)" || rc=$?
[[ "$rc" = 1 && "$(tail -2 "$sgd/out/stamp-gaps.log" | head -1)" == "stampgaps a line cut short" &&
   "$(tail -1 "$sgd/out/stamp-gaps.log")" == "refused: gpu-quiet after: R2: pid 900020 $ttmp/ck/build/release/bin/graph-check" ]] \
  || fail "a stamp-gaps refusal after a line cut short: $rc $o"; pass
if [ "$(id -u)" != 0 ]; then
  rc=0; o="$(sg STUB_GQ_AFTER=900020 STUB_SG=readonly)" || rc=$?
  [[ "$rc" = 1 && ! -e "$sgd/out/stamp-gaps.log" && -f "$sgd/out/stamp-gaps.refused.log" &&
     "$o" == *"stamp-gaps.log could not be marked refused; renamed stamp-gaps.refused.log"* ]] \
    || fail "a stamp-gaps log that does not append: $rc $o $(ls "$sgd/out")"; pass
fi

# The refused line's escaping is calibrate_io.h's (calibrate_io_test pins the same text through calibration_refused_line).
[ "$(gpu_quiet_pct 'pid 4242 ~/ck/build/release/bin/graph-check')" = 'pid%204242%20~/ck/build/release/bin/graph-check' ] &&
  [ "$(gpu_quiet_pct 'a=b,c:d;e%f')" = 'a%3Db%2Cc%3Ad%3Be%25f' ] || fail "gpu_quiet_pct"; pass

echo "run_graph_check.sh: $n cases pass"
