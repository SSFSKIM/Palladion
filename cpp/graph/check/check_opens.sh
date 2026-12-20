#!/usr/bin/env bash
# Every device graph-check and graph-cost open has the pinned frame pool and prints its line (frame_pool.h), and every
# frame they admit, record, grow or prepare waits out a Wait (frame_admit.h: admitWaiting, recordWaiting, growWaiting,
# prepareWaiting; refused here: testkit::admit, any `.admit(`, `.record(` or `.grow(`, or the same after `->`, and any
# call of graph::prepare, but the helper's own). A device opens
# through graph_open.h, whose PLD_GRAPH_OPEN and pinned comparisons pin whatever options they are given. This refuses,
# in every source of cpp/graph/check (recursively, and each source its CMakeLists.txt names outside it), any of the
# tokens that reach a device another way, wherever they appear, call or not, comment or not: testkit::open,
# testkit::options, PLD_GPU_OPEN, testkit's own comparisons (testkit::derivedEqualsOracle, ::poisonRuns,
# ::hazardProof), Device::create (not TraceDevice::create: the CPU unit tests' trace devices are not graph-check's),
# TraceDevice::running and MTLCreateSystemDefaultDevice; and a `using namespace` of testkit or an alias of it under
# another name, which would hide them. graph_open.h is the one file that may name them. A source scan, not a run: it
# sees every arm on every host, the ones a CPU run cannot open included.
# Usage: check_opens.sh [directory of the sources] (default: this script's own).
set -euo pipefail
dir="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)}"
dir="${dir%/}"
# The named exceptions, `path relative to the directory|the line's text, trimmed`. Each matches exactly one line.
allow=(
  # The helper's own test compares it with what testkit asks for; it opens nothing.
  'frame_pool_test.cpp|const gpu::DeviceOptions base = gpu::testkit::options();'
  # The helper's own admission, record and growths: the one place each is asked (frame_admit.h).
  'frame_admit.h|gpu::Admission a = w.device().admit(b, r);'
  'frame_admit.h|out.rec = d.record(frame, g, bindings, labels);'
  'frame_admit.h|e = w.onGrow(frame, frame->shortfall(g), [&](auto fire) { return frame->grow(g, std::move(fire)); });'
  'frame_admit.h|out.error = w.onGrow(frame, bytes, [&](auto fire) { return frame->grow(key, bytes, std::move(fire)); });'
  'frame_admit.h|err = w.onGrow(frame, pr.bytes, [&](auto fire) { return frame->grow(pr.key, pr.bytes, std::move(fire)); });'
  'frame_admit.h|if (graph::prepare(*p.instance, p.unit, *frame, *p.ctx, &e, PrepareOptions{&pr})) return {};'
  # The raw Metal arms' own devices: no Palladion device, so no pool; their tests validate the override instead.
  'text_to_library.mm|id<MTLDevice> device = MTLCreateSystemDefaultDevice();'
  'library_from_data.mm|id<MTLDevice> device = MTLCreateSystemDefaultDevice();'
)
s='[[:space:]]*'
# Two rule sets. `opens`: what reaches a device another way than graph_open.h, which alone may name them. `waits`: an
# admission, a record, a growth or a unit's preparation, which only the helper (frame_admit.h) asks, so every Wait waits
# for room; graph_open.h is held to these like every other source.
opens="testkit${s}::${s}(open|options|derivedEqualsOracle|poisonRuns|hazardProof)([^A-Za-z0-9_]|$)|PLD_GPU_OPEN([^A-Za-z0-9_]|$)"
opens+="|(^|[^A-Za-z0-9_])Device${s}::${s}create([^A-Za-z0-9_]|$)|TraceDevice${s}::${s}running([^A-Za-z0-9_]|$)"
opens+="|MTLCreateSystemDefaultDevice|using${s}namespace[^;]*testkit"
opens+="|namespace${s}([A-Za-z_][A-Za-z0-9_]*)${s}=[^;]*testkit"
waits="testkit${s}::${s}admit([^A-Za-z0-9_]|$)"
waits+="|(\\.|->)${s}admit([^A-Za-z0-9_]|$)|(\\.|->)${s}(record|grow)${s}\\("  # (`record` is also a field: calls only)
# A unit's preparation (graph::prepare, a free function, qualified or not; not a member's `.prepare(`).
waits+="|(^|[^A-Za-z0-9_.>])prepare${s}\\("
fail() { echo "check_opens: $*"; exit 1; }
[ -d "$dir" ] || fail "no directory $dir"
[ -f "$dir/CMakeLists.txt" ] || fail "no CMakeLists.txt in $dir"
# The sources: every C, C++ and Objective-C++ file under the directory, and each one its CMakeLists.txt names outside
# it (a path with ../); a named one that is missing fails the scan.
inside="$(find "$dir" -type f \( -name '*.cpp' -o -name '*.cc' -o -name '*.h' -o -name '*.hpp' -o -name '*.mm' \
  -o -name '*.inc' \) | LC_ALL=C sort)" || fail "the scan of $dir failed"
outside="$({ grep -oE '(\.\./)+[A-Za-z0-9_./-]+\.(cpp|cc|h|hpp|mm|inc)' "$dir/CMakeLists.txt" || true; } | LC_ALL=C sort -u)"
files=()
while IFS= read -r f; do [ -n "$f" ] && files+=("${f#"$dir"/}"); done <<< "$inside"
while IFS= read -r f; do
  [ -n "$f" ] || continue
  [ -f "$dir/$f" ] || fail "CMakeLists.txt names $f, which does not exist"
  files+=("$f")
done <<< "$outside"
[ "${#files[@]}" -gt 0 ] || fail "no source under $dir"
count=()
for i in "${!allow[@]}"; do count[$i]=0; done
bad=0
for f in "${files[@]}"; do
  tokens="$opens|$waits"
  [ "$f" = graph_open.h ] && tokens="$waits"
  n=0
  while IFS= read -r line || [ -n "$line" ]; do
    n=$((n + 1))
    [[ "$line" =~ $tokens ]] || continue
    # `namespace testkit = palladion::gpu::testkit;` alone: the alias under its own name hides nothing.
    [[ "$line" =~ ^${s}namespace${s}testkit${s}=${s}(::)?palladion${s}::${s}gpu${s}::${s}testkit${s}\;${s}$ ]] && continue
    t="$(sed -E 's/^[[:space:]]+//; s/[[:space:]]+$//' <<< "$line")"
    key="$f|$t" ok=""
    for i in "${!allow[@]}"; do
      if [ "$key" = "${allow[$i]}" ]; then ok=1; count[$i]=$((count[i] + 1)); fi
    done
    if [ -z "$ok" ]; then
      bad=1
      if [[ "$line" =~ $waits ]]; then echo "check_opens: $f:$n asks for room outside frame_admit.h's helper: $t"
      else echo "check_opens: $f:$n reaches a device outside graph_open.h: $t"; fi
    fi
  done < "$dir/$f" || fail "could not read $f"
done
for i in "${!allow[@]}"; do
  [ "${count[$i]}" = 1 ] || { echo "check_opens: the exception matches ${count[$i]} lines, not exactly one: ${allow[$i]}"; bad=1; }
done
[ "$bad" = 0 ] && echo "check_opens: ${#files[@]} sources, every device opened through graph_open.h and every room request through frame_admit.h (${#allow[@]} named exceptions)"
exit "$bad"
