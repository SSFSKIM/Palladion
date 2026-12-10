#!/usr/bin/env bash
# Local (not for merge): the tile arms' timed block. Three interleaved rounds over SIDE=CHECKOUT pairs, per
# variant, at 1080p: W-3d's frame at 1 and 8 steps, W-3d and --flat cards:8 at 8 steps with every pass timed.
#   perf/tools/cardtie/timed_arms.sh OUT "VARIANTS" ROUNDS SIDE=CHECKOUT...   (under tools/measure)
set -euo pipefail
out="$1"; variants="$2"; rounds="$3"; shift 3
mkdir -p "$out"
row() {  # round side dir args...
  local r="$1" side="$2" d="$3"; shift 3
  local load; load="$(uptime | sed 's/.*load averages*: //')"
  local j; j="$("$d/build/release/bin/pld-w3d" "$@" | tail -1)"
  local passes=false; case " $* " in *" --passes all "*) passes=true ;; esac
  printf '{"round": %s, "side": "%s", "passes_all": %s, "load": "%s", "args": "%s", "row": %s}\n' "$r" "$side" "$passes" "$load" "$*" "$j" >> "$out/rows.jsonl"
}
for ((r = 1; r <= rounds; r++)); do
  if [ -n "${DEADLINE:-}" ] && [ "$(date -u +%s)" -ge "$DEADLINE" ]; then echo "deadline: stopped before round $r"; break; fi
  for sd in "$@"; do
    side="${sd%%=*}"; d="${sd#*=}"
    for v in $variants; do
      row "$r" "$side" "$d" --size 1080p --frames 60 --steps 1 --slots 3 --transparency "$v"
      row "$r" "$side" "$d" --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v"
      row "$r" "$side" "$d" --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v" --passes all
      row "$r" "$side" "$d" --flat cards:8 --size 1080p --frames 30 --steps 8 --slots 3 --transparency "$v" --passes all
    done
  done
done
echo "rows: $(wc -l < "$out/rows.jsonl")"
