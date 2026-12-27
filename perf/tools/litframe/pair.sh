#!/usr/bin/env bash
# Inside one exclusive turn. Each film keeps both its successful serial runs and the loop's wall time.
set -eu
export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_REQUIRE_GPU=1 PLD_SIZE=$1
shift
mkdir -p "$PALLADION_RUNTIME_DIR"
chmod 700 "$PALLADION_RUNTIME_DIR"
mkdir -p "control-$PLD_SIZE" "sample-$PLD_SIZE" "rate-$PLD_SIZE"
for film; do
    echo "$film"; date -u
    for exe in control sample; do
        [[ -x ./$exe ]] || continue
        dir=$exe-$PLD_SIZE
        [[ ! -e "$dir/$film.ok" ]] || continue
        extra=()
        if [[ $exe = sample ]]; then extra=(PLD_ANSWERS=1); fi
        if timeout --foreground 150 env "${extra[@]}" PLD_COMPILE=1 PLD_DUAL=1 PLD_WARM=15 ./$exe pk80/$film.pldn "$dir/$film.jsonl" "${RANGE:-60-3800/360}" >"$dir/$film.log" 2>&1; then
            touch "$dir/$film.ok"
        else
            echo "failed $dir/$film"
        fi
        tail -12 "$dir/$film.log"
    done
    if [[ $PLD_SIZE == 1920x1080 && ! -e rate-$PLD_SIZE/$film.ok ]]; then
        if timeout --foreground 130 env PLD_LOOP=1 ./control pk80/$film.pldn "rate-$PLD_SIZE/$film.jsonl" "${RANGE:-60-3800/360}" >"rate-$PLD_SIZE/$film.log" 2>&1; then
            touch "rate-$PLD_SIZE/$film.ok"
            cat "rate-$PLD_SIZE/$film.jsonl"
        else
            tail -12 "rate-$PLD_SIZE/$film.log"
        fi
    fi
done
