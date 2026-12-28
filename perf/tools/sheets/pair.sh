#!/bin/bash
# pair.sh: older scenes by the base and by this head, twice each; the scenes with sheets twice
O=(); for n in plain desk poly gap wall gearbox classroom street_lamps; do for f in 0 13; do O+=("$n 960x540 $f"); done; done
S=(); for n in linen curtain petals tree shade card mirror front fade; do S+=("$n 960x540 0"); done
bash perf/tools/sheets/pix.sh base pair/base "${O[@]}" "plain 1920x1080 5" "desk 1920x1080 5" "classroom 1920x1080 5"
for k in 1 2; do bash perf/tools/sheets/pix.sh run pair/$k "${O[@]}" "plain 1920x1080 5" "desk 1920x1080 5" "classroom 1920x1080 5" "${S[@]}"; done
diff pair/1/md5.txt pair/2/md5.txt && echo "twice the same"; join -j 2 <(sort -k2 pair/base/md5.txt) <(sort -k2 pair/1/md5.txt) | awk '{print $1, ($2==$3?"same as the base":"OTHER than the base")}'
rm -rf pair/2/*.png
