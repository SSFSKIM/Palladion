#!/bin/bash
# On the mini, from its queue: Classroom without light by three builds in turns. mini-turns.sh queue | builds | timed | pictures (beside mini-tests.sh first)
set -uo pipefail
D=~/c1/n2-relaxed.d Q=~/.local/bin/mini-run N="Palladion C12 N2: relaxed math"
line() { cd ~; nohup "$Q" --name "$N, $2" "${@:3}" -- bash "$D/mini-turns.sh" $1 >> "$D/turns-${1// /-}.out" 2>&1 < /dev/null & }
built() { [[ -f $D/turns-$1.built && $(cat "$D/turns-$1.built") == "$(cat ~/c1/n2-relaxed-"$1"/.pld-sync-commit)" ]]; }
given() { [[ -f $D/packages-new/list.json && -d $D/final-new ]]; }
checked() {  # new texts of shaders run under validation before they run without
  [[ -f $D/checked-new ]] && return
  rm -rf "$D/msl-new" "$D/films-new" "$D/validated-new" "$D/pictures-new" "$D/rates-new"; mkdir -p "$D/msl-new"; cp -R "$D/final-new" "$D/msl-new/final"
  VALIDATE=1 MINUTES=6 ONLY=classroom,unseen_hub_gear tools/env python3 "$D/pictures.py" "$D/packages-new" "$D/validated-new" "$D/msl-new" final; local rc=$?; echo "validated $rc"; [[ $rc == 0 ]] || return 1
  touch "$D/checked-new"
}
case ${1:-} in
queue)
  line builds "two builds for a comparison" --ahead 3 --limit 40 --cores 6 --gb 7
  line timed "one shot by three builds in turns, and relaxed math off and on" --ahead 3 --limit 40 --alone
  sleep 3; tail -qn1 "$D"/turns-{builds,timed}.out;;
builds) bash "$0" build old && bash "$0" build new;;
build)
  n=$2; cd ~/c1/n2-relaxed-"$n" || exit 1; rm -f "$D/turns-$n.built"
  t=(pld-ir pld-first-3d); [[ $n == new ]] && t+=(pld-source-2d pld-source-runs pld-sky-frames pld-loop-closedform)
  tools/env bash -c 'cmake --preset release >/dev/null && nice cmake --build --preset release --target "$@" -- -j 6' _ "${t[@]}" > "$D/turns-build-$n.log" 2>&1 || { tail -20 "$D/turns-build-$n.log"; exit 1; }
  if [[ $n == old ]]; then  # its package too, since no later build's can be read by it
    rm -rf "$D/packages-old"; mkdir -p "$D/packages-old"
    tools/env python3 -c 'import sys; from pathlib import Path; sys.path.insert(0, "cpp/render/source/tests"); import rate; rate.build_package(Path("build/release"), Path(sys.argv[1]), "classroom")' "$D/packages-old" || exit 1
  fi
  cat .pld-sync-commit > "$D/turns-$n.built"; echo "built $n $(cat .pld-sync-commit)";;
timed)
  for n in old new; do built $n || {
    pgrep -f "mini-turns.sh build" > /dev/null || { echo "no build $n, and none in line"; exit 1; }
    echo "$n not built yet: lined up again"; sleep 60; line timed "one shot by three builds in turns, and relaxed math off and on" --ahead 3 --limit 40 --alone; exit 0; }; done
  given || { echo "the new base's packages or texts are not there: lined up again"; sleep 60; line timed "one shot by three builds in turns, and relaxed math off and on" --ahead 3 --limit 40 --alone; exit 0; }
  [[ $(cat "$D/built") == "$(cat ~/c1/n2-relaxed/.pld-sync-commit)" ]] || { echo "the middle build is not there"; exit 1; }
  cd ~/c1/n2-relaxed-new || exit 1; rm -rf "$D/turns"
  tools/env python3 "$D/turns.py" "$D/turns" 3; echo "turns $?"
  checked || exit 1
  MINUTES=20 tools/env python3 "$D/rates.py" "$D/packages-new" "$D/rates-new" "$D/msl-new" 3 classroom@102-1080-1-96-preview,classroom@102-1080-8-72-master,unseen_hub_gear@2400-1080-8-72-master,classroom@102-1080-1-96-preview-plain,classroom@102-1080-8-72-preview-plain base,final base,final; echo "rates $?"
  tools/env python3 "$D/films.py" "$D/packages-new" "$D/films-new" "$D/msl-new" 2; echo "timed $?";;
pictures)
  built new || { echo "no new build"; exit 1; }
  given || { echo "the new base's packages or texts are not there"; exit 1; }
  cd ~/c1/n2-relaxed-new || exit 1; checked || exit 1
  MINUTES=36 tools/env python3 "$D/pictures.py" "$D/packages-new" "$D/pictures-new" "$D/msl-new" final; echo "pictures $?";;
esac
