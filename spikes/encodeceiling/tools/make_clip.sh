#!/usr/bin/env bash
# make_clip.sh IN.mkv|PNG-glob OUT.mkv WxH FIRST COUNT [pingpong] [select-expr]
# Converts a lossless RGB render (FFV1 bgra from palladion --sink readback, or PNG frames) into the canonical
# source clip: FFV1 yuv420p in Matroska whose planes are production's conversion (rgb2i420.py). Each host
# expands it to raw I420 with:  ffmpeg -i OUT.mkv -f rawvideo -pix_fmt yuv420p clip.yuv
set -euo pipefail
in=$1 out=$2 size=$3 first=$4 count=$5 pp=${6:-} sel=${7:-}
here=$(cd "$(dirname "$0")" && pwd)
FF=${FF:-/opt/homebrew/bin/ffmpeg}
tmp=$(mktemp "${TMPDIR:-/tmp}/encceil-clip-XXXXXXXX")
vf="select='between(n\,$first\,$((first+count-1)))'"
[ -n "$sel" ] && vf="select='$sel'"
"$FF" -v error -i "$in" -vf "$vf" -fps_mode passthrough -f rawvideo -pix_fmt rgb24 - |
  python3 "$here/rgb2i420.py" --stdin --size "$size" --out "$tmp" ${pp:+--pingpong} ${KEEP:+--keep "$KEEP"}
"$FF" -v error -f rawvideo -pix_fmt yuv420p -s "$size" -r 60 -i "$tmp" -c:v ffv1 -level 3 -threads 8 -slices 16 \
  -color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv -y "$out"
echo "$out: $(( $(stat -f %z "$tmp" 2>/dev/null || stat -c %s "$tmp") / ($(echo $size | tr x '*') * 3 / 2) )) frames"
rm -f "$tmp"
