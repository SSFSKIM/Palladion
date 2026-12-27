#!/usr/bin/env bash
# Run from beside the programs and pk80/, within the GPU queue. Arguments: film:frame ...
set -eu
export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_REQUIRE_GPU=1
mkdir -p "$PALLADION_RUNTIME_DIR"
chmod 700 "$PALLADION_RUNTIME_DIR"
for pair; do
    film=${pair%:*}
    first=${pair#*:}
    dir=pictures/$film
    mkdir -p "$dir"/{base,trial}
    for program in base trial; do
        echo "$film: $program"
        if [[ $program = trial ]]; then export PLD_COUNTS=1 PLD_ANSWERS=1 PLD_COMPILE=1; else unset PLD_COUNTS PLD_ANSWERS PLD_COMPILE; fi
        PLD_PICTURES="$dir/$program" ./"$program" pk80/"$film".pldn "$dir/$program".jsonl "$((first-1))-$((first+47))" >"$dir/$program".log 2>&1 || { tail -20 "$dir/$program".log; exit 1; }
    done
    "${PYTHON:-python3}" compare.py "$dir/base" "$dir/trial" "$first" 48
    "${FFMPEG:-ffmpeg}" -y -v error -pixel_format rgba -video_size 1920x1080 -f rawvideo -i "$dir/trial/$first.rgba" -frames:v 1 -q:v 2 "$dir/first.jpg"
done
