#!/usr/bin/env bash
# K6.g's timed block: base against fix, three interleaved rounds per transparency variant, at 1080p:
# W-3d's frame GPU time at 1 and 8 steps, and with every pass timed at 8 steps; --flat cards:8 (the
# card-heavy case: two layers of one card at every pixel of the squares) and --flat layers:8 (the
# no-card arm: eight translucent mesh quads) at 8 steps with every pass timed. Run under the
# measurement lock as a whole (tools/measure perf/tools/cardtie/timed.sh ...): the benchmarks inside
# run directly. Each line of OUT/rows.jsonl is pld-w3d's own JSON, prefixed by
# the round, the side and the load average.
#   perf/tools/cardtie/timed.sh OUT BASE_CHECKOUT "VARIANTS" [rounds]   (from the fix's checkout, in tools/env)
set -euo pipefail
out="$1"; base="$2"; variants="$3"; rounds="${4:-3}"
mkdir -p "$out"
row() {  # round side args...
  local r="$1" side="$2"; shift 2
  local d=.; [ "$side" = base ] && d="$base"
  local load; load="$(uptime | sed 's/.*load averages*: //')"
  local j; j="$("$d/build/release/bin/pld-w3d" "$@" | tail -1)"
  printf '{"round": %s, "side": "%s", "load": "%s", "args": "%s", "row": %s}\n' "$r" "$side" "$load" "$*" "$j" >> "$out/rows.jsonl"
}
for ((r = 1; r <= rounds; r++)); do
  for side in base fix; do
    for v in $variants; do
      row "$r" "$side" --size 1080p --frames 60 --steps 1 --slots 3 --transparency "$v"
      row "$r" "$side" --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v"
      row "$r" "$side" --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v" --passes all
      row "$r" "$side" --flat cards:8 --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v" --passes all
      row "$r" "$side" --flat layers:8 --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v" --passes all
    done
  done
done
echo "rows: $(wc -l < "$out/rows.jsonl")"
