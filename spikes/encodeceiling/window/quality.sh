#!/usr/bin/env bash
# window/quality.sh — UNTIMED: encode every quality configuration over every clip on this host's hardware encoder
# and keep one joined file per (clip, configuration) in ~/.local/share/palladion-encodeceiling/quality/<host>/.
# VMAF/PSNR are computed elsewhere (quality/measure.py) from those files and the raw clips.
set -uo pipefail
D=$HOME/.local/share/palladion-encodeceiling
RAW=$D/src/raw
if [ "$(uname -s)" = Linux ]; then
  export PATH=$D/linux-tools/bin:$PATH
  Q=$D/quality/l4; mkdir -p "$Q"
  for c in math-manim illus 3d math-engine; do
    for n in 1080p:1920x1080:240 2160p:3840x2160:120; do
      IFS=: read -r tag size fr <<<"$n"
      [ $c = illus ] && fr=118
      spikes/encodeceiling/nvenc/matrix.sh --quality-only "$Q/$c-$tag" spikes/encodeceiling/window/l4-quality.txt \
        "$Q/nvenc-quality.jsonl" -- --input "$RAW/$c-$tag.yuv" --size $size --frames $fr >>"$Q/quality.log" 2>&1
      # keep only the joined file of each configuration
      find "$Q/$c-$tag" -type f ! -name 'joined.*' ! -name '*.json*' ! -name '*.tsv' -delete
    done
  done
else
  Q=$D/quality/mini; mkdir -p "$Q"
  python3 spikes/encodeceiling/vt/matrix.py spikes/encodeceiling/vt/matrix-quality.txt "$Q/vt-quality.jsonl" \
    --quality-only "$Q/out" >>"$Q/quality.log" 2>&1
  find "$Q/out" -type f ! -name 'joined.*' ! -name '*.json*' ! -name '*.tsv' -delete
fi
du -sh "$Q"
