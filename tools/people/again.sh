#!/bin/bash
# The second version of people whose pictures and meshes are there: again.sh <work folder> <name>...
#
# <work folder> holds pictures/<name>-{close,wide}.{png,jpg} and meshes/<name>-{close,wide}.glb (generate/pictures.py, stance.py, meshes.py),
# faces2/<name>-1*.png (generate/face_anew.py), mh/ and mp/ (MakeHuman's packs; MediaPipe's files and schp/), and a venv/ with numpy, scipy, pillow,
# mediapipe, onnxruntime, meshoptimizer, xatlas and anny. PYTHONPATH reaches python/ of a checkout whose `palladion` has figures. A person takes some 14
# minutes with three cores and 11 GB; several run side by side. Written are
#   library/<name>/   the folder that `palladion.Figure` opens
#   near/<name>.jpg   face, ear, neck, hand and foot from near, each beside its parts in colours: look at it before anybody gets the figure
#   hard/<name>.jpg   hard poses, and hard/count.json
# What each step says stands in log/<name>.txt. keep/<name>.pkl is the figure before it gets its skin: `ONE=1 again.sh` begins there, in half the time,
# when only one.py, beneath.py, sewn.py, relief.py or skin.py were changed.
here=$(cd "$(dirname "$0")" && pwd); cd "$1" || exit 1; shift; mkdir -p log keep made library near hard
export PYTHONPATH=$PYTHONPATH:$here PYTHONDONTWRITEBYTECODE=1; py=venv/bin/python
export PEOPLE_PACKS=${PEOPLE_PACKS:-$PWD/mh} PEOPLE_LANDMARKS=${PEOPLE_LANDMARKS:-$PWD/mp} PEOPLE_DATA=${PEOPLE_DATA:-$(ls -d "$PWD"/venv/lib/python3*/site-packages/anny/data)}
one() {
  n=$1; eval "$($py - "$here/people.toml" "$n" <<'P'
import shlex, sys, tomllib
p = tomllib.load(open(sys.argv[1], "rb"))[sys.argv[2]]
print(f"who={shlex.quote(p['face'])} wear={shlex.quote(p['wear'])} body='--height {p['height']} --age {p['age']} --gender {float(p['man'])} --weight {p.get('weight', .5)}'")
P
)"
  close=$(ls pictures/$n-close.*); wide=$(ls pictures/$n-wide.*)
  if [ -n "$ONE" ] && [ -s "keep/$n.pkl" ]; then $py "$here/try_one.py" "keep/$n.pkl" "made/$n" "$wear" || return
  else $py "$here/actor.py" "meshes/$n-wide.glb" "meshes/$n-close.glb" "made/$n" $body --picture "$close" --whole-picture "$wide" --wear "$wear" --who "$who" --keep "keep/$n.pkl" || return
  fi
  rm -rf "library/$n"; mkdir -p tinted; $py "$here/skin.py" "made/$n" "faces2/$n-1" "tinted/$n" || return
  mkdir "library/$n"; for p in card.toml rig.json skin.npz look.npz under.npz; do cp "tinted/$n/$n.$p" "library/$n/"; done
  $py "$here/close.py" "near/$n.jpg" "tinted/$n" neck01,0,0,.06@.17@0,60,-120 neck01,.02,0,.075@.05@0,35,90 neck01@.10@0,50,180 wrist.L@.08@20,110,-70 foot.L,-.03,0,.02@.2@20,100,-70
  $py "$here/hard.py" hard "tinted/$n"
}
for n in "$@"; do one "$n" > "log/$n.txt" 2>&1 & done; wait
for n in "$@"; do echo "$n: $(du -sh "library/$n" 2>/dev/null | cut -f1) $(grep '^[A-Za-z]*Error' "log/$n.txt" | tail -1)"; done
