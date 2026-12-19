#!/usr/bin/env bash
# Every device graph-check and graph-cost open has the pinned frame pool and prints its line (frame_pool.h): it opens
# through graph_open.h (PLD_GRAPH_OPEN with graphCheckOptions(), or a testkit comparison given graphCheckOptions() and
# a framePoolCase). This refuses, in the sources under cpp/graph/check, any other device open: testkit::open,
# PLD_GPU_OPEN, testkit::options(), a testkit comparison that opens its own devices (derivedEqualsOracle, poisonRuns,
# hazardProof) without graphCheckOptions(), Device::create, TraceDevice::running and a raw MTLCreateSystemDefaultDevice.
# The CPU unit tests' TraceDevice::create is not graph-check's and is not refused. A source scan, not a run: it sees
# every arm on every host, the ones a CPU run cannot open included.
# Usage: check_opens.sh [directory of the sources] (default: this script's own).
set -euo pipefail
dir="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)}"
# The named exceptions, `file|the line's text, trimmed`. Each must still match a line: a stale one is refused too.
allow=(
  # validated(): reads the validation the process asks for; opens nothing.
  'graph_check.cpp|if (!testkit::options().validation)'
  # The helper itself, and PLD_GRAPH_OPEN's own PLD_GPU_OPEN.
  'graph_open.h|inline gpu::DeviceOptions graphCheckOptions() { return pinFramePool(gpu::testkit::options(), graphCheckFramePool()); }'
  'graph_open.h|PLD_GPU_OPEN(dev, opts);        \'
  # frame_pool_test.cpp: the helper's own test compares it with what testkit asks for; opens nothing.
  'frame_pool_test.cpp|const gpu::DeviceOptions base = gpu::testkit::options();'
  # The raw Metal arms' own devices (no Palladion device, no pool; their tests validate the override instead).
  'text_to_library.mm|id<MTLDevice> device = MTLCreateSystemDefaultDevice();'
  'library_from_data.mm|id<MTLDevice> device = MTLCreateSystemDefaultDevice();'
)
# Device::create, not TraceDevice::create: the CPU unit tests' trace devices are not graph-check's.
opens='testkit::open\(|PLD_GPU_OPEN\(|testkit::options\(|(^|[^A-Za-z0-9_])Device::create\(|TraceDevice::running\(|MTLCreateSystemDefaultDevice\('
bad=0 used=" "
while IFS= read -r f; do
  base="${f##*/}" n=0
  while IFS= read -r line; do
    n=$((n + 1))
    t="$(sed -E 's/^[[:space:]]+//; s/[[:space:]]+$//' <<< "$line")"
    case "$t" in //*|'*'*) continue ;; esac  # a comment line
    hit=""
    [[ "$t" =~ $opens ]] && hit=1
    [[ "$t" =~ (derivedEqualsOracle|poisonRuns|hazardProof)\( && ! "$t" =~ graphCheckOptions\(\) ]] && hit=1
    [ -n "$hit" ] || continue
    ok=""
    for i in "${!allow[@]}"; do
      if [ "$base|$t" = "${allow[$i]}" ]; then ok=1; used+="$i "; fi
    done
    [ -n "$ok" ] || { echo "check_opens: $base:$n opens a device outside graph_open.h: $t"; bad=1; }
  done < "$f"
done < <(find "$dir" -maxdepth 1 -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.mm' -o -name '*.inc' \) | LC_ALL=C sort)
for i in "${!allow[@]}"; do
  [[ "$used" == *" $i "* ]] || { echo "check_opens: an exception matches no line (stale): ${allow[$i]}"; bad=1; }
done
[ "$bad" = 0 ] && echo "check_opens: every device open under ${dir##*/} comes through graph_open.h (${#allow[@]} named exceptions)"
exit "$bad"
