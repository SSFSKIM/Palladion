#!/bin/bash
# Joins the chunks vtceil wrote (DIR/chunks.txt, DIR/manifest.env) by stream copy into one file, then checks with
# ffprobe that it holds every frame with strictly increasing timestamps.
#   concat.sh DIR OUT.mp4|OUT.mov
# Annex B chunks (HEVC, H.264, no frame reordering: vtceil writes a reordering stream as .mov) are concatenated byte for byte (each starts with an IDR and its parameter sets) and
# muxed at FPS; .mov chunks (ProRes, or --container mov) are joined with ffmpeg's concat demuxer.
# ffmpeg/ffprobe: $FFMPEG/$FFPROBE, else the ones on PATH (tools/env's pinned build), else Homebrew's.
set -euo pipefail
dir=${1:?chunk directory}; out=${2:?output file}
. "$dir/manifest.env"
pick() { command -v "$1" 2>/dev/null || echo "/opt/homebrew/bin/$1"; }
FFMPEG=${FFMPEG:-$(pick ffmpeg)}; FFPROBE=${FFPROBE:-$(pick ffprobe)}
rm -f "$out"
if [ "$CONTAINER" = annexb ]; then
  fmt=$([ "$CODEC" = hevc ] && echo hevc || echo h264)
  tag=$([ "$CODEC" = hevc ] && echo "-tag:v hvc1" || echo "")
  while read -r f; do cat "$dir/$f"; done < "$dir/chunks.txt" |
    "$FFMPEG" -v error -nostdin -f "$fmt" -framerate "$FPS" -i - -c copy $tag "$out"
else
  list=$(mktemp "${TMPDIR:-/tmp}/vtceil-concat.XXXXXX")
  while read -r f; do printf "file '%s'\n" "$(cd "$dir" && pwd)/$f"; done < "$dir/chunks.txt" > "$list"
  "$FFMPEG" -v error -nostdin -f concat -safe 0 -i "$list" -c copy "$out"
  rm -f "$list"
fi
n=$("$FFPROBE" -v error -select_streams v:0 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$out")
mono=$("$FFPROBE" -v error -select_streams v:0 -show_entries packet=pts -of csv=p=0 "$out" | sort -n |
       awk 'NR>1 && $1<=prev {bad++} {prev=$1} END {print bad+0}')
echo "concat.sh: $out: $n frames (expected $FRAMES), $mono repeated timestamps"
[ "$n" = "$FRAMES" ] && [ "$mono" = 0 ]
