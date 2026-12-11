#!/usr/bin/env bash
# Joins nvceil's chunk files into one MP4 by stream copy and checks the frame count.
#   concat.sh DIR OUT.mp4 [FPS=60] [EXPECTED_FRAMES]
# The chunks (each opening with an IDR and its parameter sets) are concatenated and remuxed without re-encoding:
# H.264/HEVC through nvceil's chunk_####.ts (they carry NVENC's timestamps; raw Annex B has none, so a stream with
# B-frames would come out in decode order), AV1 through chunk_####.obu. Raw .hevc/.h264 only when no .ts exist. ffmpeg: $NVCEIL_FFMPEG, else
# ~/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg, else ffmpeg on PATH (tools/env's pinned one).
set -euo pipefail
[ $# -ge 2 ] || { sed -n '2,6p' "$0" >&2; exit 2; }
dir=$1 out=$2 fps=${3:-60} expect=${4:-}
ff=${NVCEIL_FFMPEG:-}
[ -n "$ff" ] || { ff=$HOME/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg; [ -x "$ff" ] || ff=ffmpeg; }
fp=$(dirname "$ff")/ffprobe; [ "$ff" = ffmpeg ] && fp=ffprobe
shopt -s nullglob
for ext in ts obu hevc h264; do chunks=("$dir"/chunk_*."$ext"); [ ${#chunks[@]} -gt 0 ] && break; done
[ ${#chunks[@]} -gt 0 ] || { echo "concat.sh: no chunk_*.{ts,obu,hevc,h264} in $dir" >&2; exit 1; }
es=$(mktemp "$dir/.concat.XXXXXX")
trap 'rm -f "$es"' EXIT
cat "${chunks[@]}" > "$es"   # the glob sorts chunk_0000, chunk_0001, ...
tag=(); [ "$ext" = hevc ] && tag=(-tag:v hvc1)
if [ "$ext" = ts ]; then
  [ -n "$(ls "$dir"/chunk_0000.hevc 2>/dev/null)" ] && tag=(-tag:v hvc1)
  in=(-f mpegts -i "$es")
else
  in=(-f "$ext" -framerate "$fps" -i "$es")
fi
"$ff" -v error -nostdin -y "${in[@]}" -map 0:v:0 -c copy "${tag[@]}" "$out"
n=$("$fp" -v error -select_streams v:0 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$out")
echo "concat.sh: ${#chunks[@]} chunks -> $out, $n frames"
if [ -n "$expect" ] && [ "$n" != "$expect" ]; then echo "concat.sh: FAIL: $n frames, $expect expected" >&2; exit 1; fi
