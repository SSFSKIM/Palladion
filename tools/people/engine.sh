#!/bin/bash
# A figure as the engine draws it, which shows what the sheets of close.py can't: ridges in the relief, borders, lids, the inside of a mouth.
#   engine.sh pack <work folder> <figure's folder> <tag>             packages pack/{near,shot,raise}_<tag>.pldn: the face, the whole person, a raised arm (seconds, no card)
#   engine.sh draw <work folder> near_<tag>=22,46 raise_<tag>=24 ... those frames as pic/<package>/<frame>.jpg (seconds each, on a card)
# The figure's folder is given in full or from the work folder. <work folder>/tree holds python/, shaders/ and the *.fbs and *.toml of cpp/ir and cpp/daemon of one commit, and that commit's build/release/bin/{palladion,palladiond}
# and build/release/cpp/ir/pld-ir: all of one build, or the daemon refuses the package. TOOLS_ENV names the tools/env of a checkout.
here=$(cd "$(dirname "$0")" && pwd); eval "$("${TOOLS_ENV:-$HOME/c1/Palladion/tools/env}" --print)"; do=$1; cd "$2" || exit 1; E=$PWD; R=$E/tree/build/release
export PYTHONPATH=$E/tree/python:$here:$PYTHONPATH PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH PALLADION_DAEMON=$R/bin/palladiond PALLADION_PLD_IR=$R/cpp/ir/pld-ir
export PALLADION_RUNTIME_DIR=/tmp/people-engine PALLADION_CACHE_DIR=$E/cache PALLADION_DAEMON_IDLE_EXIT=20
mkdir -p -m700 $PALLADION_RUNTIME_DIR; mkdir -p pack pic
if [ "$do" = pack ]; then
  for w in near shot raise; do rm -rf tp; FIG=$(cd "$3" && pwd) python3 "$here/$w.py" --out tp --build 2>&1 | tail -5; mv tp/*.pldn "pack/${w}_$4.pldn"; done; rm -rf tp
else
  shift 2
  for a in "$@"; do n=${a%%=*}; rm -rf "pic/$n"; palladion render "pack/$n.pldn" --out "pic/$n" --frames "${a#*=}" --no-cache 2>&1 | tail -2
    for q in "pic/$n"/frames/*.rgba; do ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s 1920x1080 -i "$q" -q:v 2 "pic/$n/$(basename "${q%.rgba}").jpg"; done; rm -rf "pic/$n/frames"; done; ls pic/*
fi
