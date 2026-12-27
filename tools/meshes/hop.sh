#!/bin/bash
# hop.sh bend | draw <first> <last> <step>: a coated rabbit sits, sniffs and hops twice, in our engine: every frame a folder of bent.py, every picture a scene of its own. Under l4-run.
cd ~/mc; H=/tmp/mc-hop; mkdir -p $H; ln -sfn $H hop
case $1 in
bend)
  echo '[[2, 0, 2.2, "stay"], [1, 0, 1.0, "go"], [1, 0, 1.0, "go"], [2, 0, 1.2, "stay"]]' > $H/plan.json
  ./cpuenv.sh python3 bent.py glb/rabbit-moves.glb in/rabbit-walks.glb $H/plan.json $H --rest --made made/rabbit-moves;;
draw)
  export SUBJECT=rabbit HIGH=1 ROUGH=.62 ONLY=1 ALOFT=1 LINES_=2 SHOT='{"to": [0, -0.95, 0.42], "wide": 3.3, "side": 68, "up": 7, "near": {"to": [0, -0.3, 0.7], "wide": 0.9, "side": 30, "up": 6}}'
  for f in $(seq $2 $4 $3); do n=$(printf %04d $f); [ -f hopped/$n.jpg ] && continue; [ -f $H/$n/coat.npz ] || continue; mkdir -p hopped /tmp/mc-hopped/$n
    MADE=hop/$n ./draw.sh /tmp/mc-hopped/$n --render; (. ~/pbw/venv/bin/activate; python3 sheet.py /tmp/mc-hopped/$n); mv /tmp/mc-hopped/$n/near.jpg hopped/$n.jpg; done;;
esac
