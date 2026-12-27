#!/usr/bin/env bash
# Run from beside the programs and pk80/, within the GPU queue. Arguments: film:frame ...
set -eu
export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_REQUIRE_GPU=1
mkdir -p "$PALLADION_RUNTIME_DIR"
chmod 700 "$PALLADION_RUNTIME_DIR"
if cmp -s base trial; then echo "the control and trial are the same binary" >&2; exit 1; fi
sha256sum base trial
cold=$(mktemp -d "$PWD/driver-XXXXXX")
failed=0
for pair; do
    film=${pair%:*}
    first=${pair#*:}
    dir=pictures/$film
    mkdir -p "$dir"/{base,trial}
    for program in base trial; do
        echo "$film: $program"
        if [[ $program = trial ]]; then
            export PLD_COUNTS=1 PLD_ANSWERS=1 PLD_COMPILE=1 __GL_SHADER_DISK_CACHE_PATH="$cold"
        else
            unset PLD_COUNTS PLD_ANSWERS PLD_COMPILE __GL_SHADER_DISK_CACHE_PATH
        fi
        if ! PLD_PICTURES="$dir/$program" timeout --foreground 180 ./"$program" pk80/"$film".pldn "$dir/$program".jsonl "$((first-1))-$((first+47))" >"$dir/$program".log 2>&1; then
            tail -20 "$dir/$program".log
            failed=1
            continue 2
        fi
    done
    "${PYTHON:-python3}" compare.py "$dir/base" "$dir/trial" "$first" 48
    "${FFMPEG:-ffmpeg}" -y -v error -pixel_format rgba -video_size 1920x1080 -f rawvideo -i "$dir/trial/$first.rgba" -frames:v 1 -q:v 2 "$dir/first.jpg"
    touch "$dir/$first.ok"
done
exit "$failed"
