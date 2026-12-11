#!/usr/bin/env bash
# sw_sweep.sh RAWDIR OUTDIR RESULTS.jsonl [clip-size ...]
# Untimed quality sweep of the software encoders (x264, x265, SVT-AV1): each preset at three quality
# points over the given clips (e.g. math-manim-1080p), closed GOP = 120 frames, no scene-cut keyframes,
# then quality/measure.py against the raw I420 source. Uses $FF (default: the spike's Linux tool set).
set -euo pipefail
raw=$1 out=$2 res=$3; shift 3
here=$(cd "$(dirname "$0")" && pwd)
FF=${FF:-$HOME/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg}
TH=${THREADS:-16}
mkdir -p "$out"
cfgs=(
  "x264-veryfast libx264 -preset veryfast -crf"     "16 20 24"
  "x264-medium   libx264 -preset medium -crf"       "16 20 24"
  "x265-veryfast libx265 -preset veryfast -crf"     "18 22 26"
  "x265-fast     libx265 -preset fast -crf"         "18 22 26"
  "x265-medium   libx265 -preset medium -crf"       "18 22 26"
  "svtav1-p10    libsvtav1 -preset 10 -crf"         "25 32 40"
  "svtav1-p8     libsvtav1 -preset 8 -crf"          "25 32 40"
  "svtav1-p6     libsvtav1 -preset 6 -crf"          "25 32 40"
)
for clip in "$@"; do
  case $clip in *1080p) size=1920x1080;; *2160p) size=3840x2160;; esac
  src=$raw/$clip.yuv
  for ((i = 0; i < ${#cfgs[@]}; i += 2)); do
    read -r label codec rest <<<"${cfgs[i]}"
    for q in ${cfgs[i+1]}; do
      f=$out/$clip.$label.q$q.mp4
      extra=()
      case $codec in
        libx265) extra=(-x265-params "keyint=120:min-keyint=120:scenecut=0:open-gop=0:pools=$TH:log-level=error");;
        libx264) extra=(-g 120 -keyint_min 120 -sc_threshold 0 -threads "$TH");;
        libsvtav1) extra=(-g 120 -svtav1-params "irefresh-type=2:scd=0:lp=$TH");;
      esac
      if [ ! -s "$f" ]; then
        t0=$(date +%s.%N)
        nice "$FF" -v error -f rawvideo -pix_fmt yuv420p -s $size -r 60 -color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 -i "$src" -c:v $codec $rest $q "${extra[@]}" \
          -color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv -y "$f"
        t1=$(date +%s.%N)
      else t0=0 t1=0; fi
      python3 "$here/measure.py" --ffmpeg "$FF" --src "$src" --size $size --threads "$TH" \
        --tag encoder=$label --tag q=$q --tag clip=$clip --tag untimed_wall_s=$(echo "$t1 - $t0" | bc) "$f" >> "$res"
    done
  done
done
