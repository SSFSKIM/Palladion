#!/bin/bash
# parts.sh OUT AT: every drawing of the room face on, on black and on white (day.py)
out=$1 at=$2; mkdir -p $out
export PALLADION_FRAME_PATH=loop PALLADION_RUNTIME_DIR=$(mktemp -d)
[ -n "$CARD" ] || export PALLADION_GPU_ADAPTER=llvmpipe VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD
python3 examples/clockmaker/day.py --list > $out/parts.json || exit 1
one() { n=$1 s=$2; w=; [ $s = w ] && w=--white; d=$(mktemp -d); python3 examples/clockmaker/day.py --part "$n" $w --at $AT --out $d > $d/log 2>&1; mv $d/*.frame.png "$OUT/$n.$s.png" || { echo "== $n"; tail -5 $d/log; }; rm -rf $d; }
export -f one; export OUT=$out AT=$at
python3 -c "
import json
for n in [*json.load(open('$out/parts.json')), 'moth']:
    for s in 'kw': print(n + '|' + s)" | xargs -d '\n' -P 6 -I{} bash -c 'x="{}"; one "${x%|*}" "${x#*|}"'
ls $out | wc -l
