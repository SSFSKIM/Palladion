#!/bin/bash
# Deterministic sample: sorted relative paths, every k-th, k = ceil(n/300). Writes svg-sets/<set>/ and a manifest.
set -euo pipefail
B=~/.local/share/palladion-spikes/s2/src-repos; S=~/.local/share/palladion-spikes/s2/svg-sets
M=$S/emoji-manifest.txt; : > $M
for r in fluentui-emoji openmoji twemoji; do
  rm -rf $S/$r; mkdir -p $S/$r
  ( cd $B/$r && find . -name '*.svg' -not -path './.git/*' | LC_ALL=C sort ) > /tmp/s2svg-$r.list
  n=$(wc -l < /tmp/s2svg-$r.list); k=$(( (n + 299) / 300 ))
  awk -v k=$k 'NR % k == 1 || k == 1' /tmp/s2svg-$r.list | while read -r p; do
    f=$(echo "${p#./}" | tr '/ ' '__'); cp "$B/$r/$p" "$S/$r/$f"
  done
  echo "$r sha=$(git -C $B/$r rev-parse HEAD) total=$n k=$k sampled=$(ls $S/$r | wc -l)" >> $M
done
cat $M
