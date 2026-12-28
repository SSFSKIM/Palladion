#!/usr/bin/env bash
# From beside pk80/ and ./sparse, via l4-run alone. Five spans, one
# process each, four uncounted frames then four counted. No clock rows.
set -eu
export PALLADION_GPU_SHARE_MEMORY=0 PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_REQUIRE_GPU=1
mkdir -m700 -p "$PALLADION_RUNTIME_DIR" short results
for f in before_play lens_aperture reading_room saddle hub_gear after_rain container_port down_landscape; do
    for start in 60 780 1140 1500 2220; do
        s=short/$f-$start
        if [[ -e $s.done ]]; then continue; fi
        if ((SECONDS>465)); then exit 0; fi
        echo "$f $start $(date -u)"
        PLD_COUNTS=1 PLD_FINE=$s.txt timeout --foreground 100 ./sparse pk80/"$f".pldn "$s".jsonl "$start-$((start+7))" > "$s".log 2>&1 || { tail -30 "$s".log; exit 1; }
        awk -v first=$((start+4)) '$1 >= first' "$s".txt > "$s".kept
        # The lens is stationary at 13s. There may be no light work;
        # rows.py checks every such absence against the control passes.
        test -s "$s".jsonl
        touch "$s".done
    done
    cat short/"$f"-*.kept >results/"$f".txt
    cat short/"$f"-*.jsonl >results/"$f".jsonl
    touch results/"$f".done
done
