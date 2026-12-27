#!/usr/bin/env bash
set -eu
export PALLADION_RUNTIME_DIR="$PWD/holdrt" PALLADION_REQUIRE_GPU=1
mkdir -p -m700 "$PALLADION_RUNTIME_DIR"
fail=0
for pair in hub_cut:0 down_landscape:899 hub_gear:1999 after_rain:1899 container_port:2707; do
  film=${pair%:*}; start=${pair#*:}; dir=proof/$film
  mkdir -p "$dir"/{before,after}
  for arm in before after; do
    opts=()
    if [[ "$arm" = after ]]; then opts=(PLD_HOLD=1 PLD_VIEWS=1); fi
    if ! timeout --foreground 150 env "${opts[@]}" PLD_PICTURES="$dir/$arm" ./hold "pk80/$film.pldn" "$dir/$arm.jsonl" "$start-$((start+36))" >"$dir/$arm.log" 2>&1; then
      echo "$film $arm failed"; tail -9 "$dir/$arm.log"; fail=1; continue 2
    fi
  done
  "$PYTHON" compare.py "$dir/before" "$dir/after" $((start+1)) 36
  grep '^held ' "$dir/after.log" | head -12
  touch "$dir/complete"
done
exit "$fail"
