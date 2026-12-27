#!/usr/bin/env bash
# From beside pk80/ with one local copy of the probe as ./count and the unmodified control as ./base.
set -eu
export PALLADION_GPU_SHARE_MEMORY=0 PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_REQUIRE_GPU=1
mkdir -m700 -p "$PALLADION_RUNTIME_DIR" result
mode=$1
shift
for pair; do
    f=${pair%:*}
    start=${pair#*:}
    echo "$f $(date -u)"
    if [[ $mode == counts ]]; then
        if [[ -f result/$f.done ]]; then continue; fi
        PLD_FINE=result/$f.txt ./count pk80/"$f".pldn result/"$f".jsonl 60-3800/360 > result/"$f".log 2>&1 || { tail -30 result/"$f".log; exit 1; }
        tail -6 result/"$f".log
        touch result/"$f".done
    else
        mkdir -p frames/"$f"
        PLD_PICTURES=frames/"$f" ./base pk80/"$f".pldn frames/"$f".jsonl "$((start-1))-$((start+11))" > frames/"$f".log 2>&1 || { tail -20 frames/"$f".log; exit 1; }
        ff=("$HOME"/.local/share/palladion-deps/linux-x86_64/pkgs/ffmpeg-*/bin/ffmpeg)
        cat frames/"$f"/*.rgba | "${ff[0]}" -y -v error -threads 1 -s 1920x1080 -pix_fmt rgba -f rawvideo -r 12 -i - -q:v 3 -threads 1 frames/"$f"/%d.jpg
        cat frames/"$f"/*.rgba | "${ff[0]}" -y -v error -threads 1 -s 1920x1080 -pix_fmt rgba -f rawvideo -r 12 -i - -vf 'crop=600:336' -threads 1 frames/"$f".gif
    fi
done
