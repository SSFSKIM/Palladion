#!/usr/bin/env bash
set -eu
export PALLADION_RUNTIME_DIR="$PWD/statrt" PALLADION_REQUIRE_GPU=1
mkdir -p -m700 "$PALLADION_RUNTIME_DIR"
for pair in "${@}"; do
    film=${pair%:*}; start=${pair#*:}
    dir=stats/$film
    for arm in ref other clear again; do
        mkdir -p "$dir/$arm"
        opts=()
        if [[ "$arm" = clear || "$arm" = again ]]; then opts=(PLD_EMPTY=1); fi
        timeout --foreground 100 env "${opts[@]}" PLD_PICTURES="$dir/$arm" ./stamp pk80/$film.pldn "$dir/$arm.jsonl" "$start-$((start+36))" >"$dir/$arm.log" 2>&1 || { tail -14 "$dir/$arm.log"; exit 1; }
    done
    "$PYTHON" compare.py "$dir/ref" "$dir/other" $((start+1)) 36
    "$PYTHON" compare.py "$dir/clear" "$dir/again" $((start+1)) 36
done
