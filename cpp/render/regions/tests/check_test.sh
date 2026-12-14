#!/usr/bin/env bash
# Fake the two executors, never a device. A different passing test must not mask a missing one.
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$(dirname "$0")/../check.sh" "$tmp/check.sh"
mkdir -p "$tmp/cpp/gpu/testkit"
cat > "$tmp/list" <<'LIST'
#!/usr/bin/env bash
[[ $1 == --gtest_list_tests ]] || exit 2
printf 'RegionsGpu.\n  Picture\n  Mesh\n'
LIST
cat > "$tmp/cpp/gpu/testkit/run_battery.sh" <<'STUB'
#!/usr/bin/env bash
set -eu
[[ $GTEST_FILTER == 'RegionsGpu.*' ]]
if [[ $PALLADION_GATE_HOST == mac ]]; then
  [[ $PALLADION_BATTERY_EXECUTORS == metal,kosmickrisp ]]
else
  [[ $PALLADION_BATTERY_EXECUTORS == lavapipe ]]
fi
[[ -z ${VK_DRIVER_FILES-}${GTEST_TOTAL_SHARDS-}${PALLADION_GPU_NO_VALIDATION-} ]]
for e in ${PALLADION_BATTERY_EXECUTORS//,/ }; do
  [[ $e == lavapipe && $MODE == absent ]] && break
  [[ $e == kosmickrisp && $MODE == absent ]] && break
  echo "== $e DRIVER=/private/a"
  echo '/private/log: NOTE text NAME=abc'
  echo '[       OK ] RegionsGpu.Picture (4 ms)'
  case "$e:$MODE" in
    metal:skip) echo '[  SKIPPED ] RegionsGpu.Mesh' ;;
    metal:other) echo '[       OK ] RegionsGpu.Other (3 ms)' ;;
    *) echo '[       OK ] RegionsGpu.Mesh (3 ms)' ;;
  esac
  [[ $e == metal && $MODE == crash ]] || echo '[==========] 2 tests from 1 test suite ran. (7 ms total)'
done
exit 0
STUB
chmod +x "$tmp/list" "$tmp/cpp/gpu/testkit/run_battery.sh"
cd "$tmp"
export PALLADION_GATE_HOST=mac GTEST_TOTAL_SHARDS=2 VK_DRIVER_FILES=bad PALLADION_GPU_NO_VALIDATION=1
for mode in good absent skip other crash; do
  rc=0
  MODE=$mode bash check.sh ./list out >log 2>&1 || rc=$?
  if [[ $mode == good ]]; then
    [[ $rc == 0 ]] || { cat log; exit 1; }
  else
    [[ $rc != 0 ]] || { echo "false pass: $mode"; exit 1; }
    grep -Eq 'kosmickrisp|metal' log
  fi
  if grep -E '/private/|DRIVER=|NAME=' log; then exit 1; fi
done
export PALLADION_GATE_HOST=linux PALLADION_LAVAPIPE_ICD="$tmp/manifest"
if MODE=good bash check.sh ./list out >log 2>&1; then exit 1; fi
touch manifest
MODE=good bash check.sh ./list out
if MODE=absent bash check.sh ./list out >log 2>&1; then exit 1; fi
grep -q lavapipe log
