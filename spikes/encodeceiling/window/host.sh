#!/usr/bin/env bash
# window/host.sh [parts] — the spike's timed batch on one host, run from the checkout's root UNDER tools/measure
# (one lock for everything; nothing here calls tools/measure again). parts: any of enc sw kproc e2e (default all).
#   L4:   T=$(tools/l4 token); tools/on l4 "TOKEN=$T tools/measure spikes/encodeceiling/window/host.sh"
#   mini: tools/gate hold mac --timed --timeout 35 -- 'spikes/encodeceiling/vt/build.sh && tools/measure spikes/encodeceiling/window/host.sh'
# Results: ~/.local/share/palladion-encodeceiling/results/<host>-<UTC stamp>/*.jsonl (+ logs).
set -uo pipefail
[ -n "${PALLADION_MEASURE_LOCK_FILE:-}" ] || { echo "run me under tools/measure" >&2; exit 2; }
parts=${*:-enc sw kproc e2e}
D=$HOME/.local/share/palladion-encodeceiling
RAW=$D/src/raw PKG=$D/pkg
os=$(uname -s)
stamp=$(date -u +%Y%m%dT%H%MZ)
if [ "$os" = Linux ]; then host=l4; FF=$D/linux-tools/bin/ffmpeg; SCR=/dev/shm/encceil-$$; NCPU=$(nproc)
else host=mini; FF=/opt/homebrew/bin/ffmpeg; SCR=$D/scratch-$$; NCPU=$(sysctl -n hw.ncpu); fi
R=$D/results/$host-$stamp; mkdir -p "$R" "$SCR"
CLI=build/release/bin/palladion
log() { echo "[$(date -u +%H:%M:%S)] $*" | tee -a "$R/host.log"; }
meta() { echo "{\"host\": \"$host\", \"utc\": \"$(date -u +%FT%TZ)\", \"load\": \"$(uptime | sed 's/.*load averages*: //')\", \"token\": \"${TOKEN:-}\", \"what\": \"$1\"}" >> "$R/meta.jsonl"; }
trap 'rm -rf "$SCR"' EXIT
load1() { if [ "$os" = Linux ]; then cut -d' ' -f1 /proc/loadavg; else sysctl -n vm.loadavg | awk '{print $2}'; fi; }
if [ -n "${MAX_LOAD:-}" ] && awk -v l="$(load1)" -v m="$MAX_LOAD" 'BEGIN{exit !(l>m)}'; then
  echo "host.sh: one-minute load $(load1) is above MAX_LOAD=$MAX_LOAD; not starting" >&2; exit 3; fi

if [[ " $parts " == *" enc "* ]]; then
  meta enc-start
  if [ $host = l4 ]; then
    export PATH=$D/linux-tools/bin:$PATH
    for res in 1080:1920x1080:480:1080p 2160:3840x2160:240:2160p; do
      IFS=: read -r n size frames tag <<<"$res"
      log "nvceil $n"
      spikes/encodeceiling/nvenc/matrix.sh spikes/encodeceiling/window/l4-$n.txt "$R/nvenc-$n.jsonl" -- \
        --input "$RAW/math-manim-$tag.yuv" --size $size --frames $frames --loops 12 --token "${TOKEN:-}" 2>>"$R/nvenc.log"
    done
  else
    log "vtceil matrix"
    python3 spikes/encodeceiling/vt/matrix.py spikes/encodeceiling/vt/matrix-mini.txt "$R/vt.jsonl" >>"$R/vt.log" 2>&1
  fi
  meta enc-end
fi

if [[ " $parts " == *" sw "* ]]; then
  meta sw-start
  sw() {  # label size clip frames codec args...
    local label=$1 size=$2 clip=$3 frames=$4; shift 4
    local t0 t1; t0=$(python3 -c 'import time;print(time.monotonic())')
    "$FF" -v error -stream_loop ${SWLOOP:-0} -f rawvideo -pix_fmt yuv420p -s $size -r 60 -color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 -i "$RAW/$clip.yuv" -frames:v $frames "$@" -f null - 2>>"$R/sw.log"
    local rc=$?; t1=$(python3 -c 'import time;print(time.monotonic())')
    python3 -c "import json,sys;f=$frames;w=$t1-$t0;print(json.dumps({'label':'$label','clip':'$clip','frames':f,'wall_s':round(w,3),'fps':round(f/w,2),'rc':$rc,'threads':$NCPU,'load1_after':'$(load1)'}))" | tee -a "$R/sw.jsonl"
  }
  X265="keyint=120:min-keyint=120:scenecut=0:open-gop=0:log-level=error"
  for c in ${SW_CLIPS:-math-manim-1080p:1920x1080:480 math-manim-2160p:3840x2160:120}; do
    IFS=: read -r clip size fr <<<"$c"
    log "sw $clip"
    sw x264-veryfast-crf20 $size $clip $fr -c:v libx264 -preset veryfast -crf 20 -g 120 -sc_threshold 0
    sw x265-veryfast-crf22 $size $clip $fr -c:v libx265 -preset veryfast -crf 22 -x265-params $X265
    sw x265-medium-crf22   $size $clip $fr -c:v libx265 -preset medium -crf 22 -x265-params $X265
    sw svtav1-p10-crf32    $size $clip $fr -c:v libsvtav1 -preset 10 -crf 32 -g 120 -svtav1-params irefresh-type=2:scd=0
    sw svtav1-p8-crf32     $size $clip $fr -c:v libsvtav1 -preset 8 -crf 32 -g 120 -svtav1-params irefresh-type=2:scd=0
  done
  if [ $host = mini ]; then  # does a CPU encoder beside the media engine slow it? (both for 12 s)
    log "sw beside VT"
    B=spikes/encodeceiling/vt/build/vtceil
    $B run --src "$RAW/math-manim-1080p.yuv" --size 1920x1080 --codec hevc --frames 480 --duration 12 --speed 1 --realtime 1 \
      --json "$R/sw-beside.jsonl" --tag beside-alone >>"$R/sw.log" 2>&1
    $B run --src "$RAW/math-manim-1080p.yuv" --size 1920x1080 --codec hevc --frames 480 --duration ${BESIDE_S:-12} --speed 1 --realtime 1 \
      --json "$R/sw-beside.jsonl" --tag beside-with-svt >>"$R/sw.log" 2>&1 &
    vpid=$!
    sw svtav1-p10-beside 1920x1080 ${BESIDE_CLIP:-math-manim-1080p} ${BESIDE_FRAMES:-480} -c:v libsvtav1 -preset 10 -crf 32 -g 120 -svtav1-params irefresh-type=2:scd=0
    wait $vpid
  fi
  meta sw-end
fi

if [[ " $parts " == *" kproc "* ]]; then
  meta kproc-start
  KP="python3 spikes/encodeceiling/tools/kproc.py --cli $CLI --out $SCR/kp --discard"
  pin=""; [ $host = l4 ] && pin=--pin
  ks=1,2,4,8; [ $host = mini ] && ks=1,2,4
  for p in master-1080p master-4k; do
    log "kproc $p"
    # the encoder's ceiling through today's hand-off: one frame re-sent for every picture
    $KP --package $PKG/vertex_form/scene.pldn --preset $p --mode encode --k 1,2 --repeat-frame 260 --count $([ $p = master-4k ] && echo 1200 || echo 3000) \
      --tag part=resend >> "$R/kproc.jsonl" 2>>"$R/kproc.log"
    # K pipelines on disjoint frame lists: finished files, then frames alone
    $KP --package $PKG/vertex_form/scene.pldn --preset $p --mode encode --k $ks --frames 0-521 --times $([ $p = master-4k ] && echo 1 || echo 3) $pin \
      --tag part=encode >> "$R/kproc.jsonl" 2>>"$R/kproc.log"
    $KP --package $PKG/vertex_form/scene.pldn --preset $p --mode render --k $ks --frames 0-521 $pin \
      --tag part=render >> "$R/kproc.jsonl" 2>>"$R/kproc.log"
  done
  meta kproc-end
fi

if [[ " $parts " == *" e2e "* ]]; then
  meta e2e-start
  for p in master-1080p master-4k; do
    log "e2e foundation_seams $p"
    python3 spikes/encodeceiling/tools/kproc.py --cli $CLI --out $SCR/e2e --discard --package $PKG/foundation_seams/scene.pldn \
      --preset $p --mode encode --k 1 --frames 0-1695 --tag part=e2e >> "$R/kproc.jsonl" 2>>"$R/kproc.log"
  done
  meta e2e-end
fi
log done
