#!/bin/bash
# every version of the shot, one after another; all.sh ART OUT     (ART is copied first: its author may be writing to it)
cd "$(dirname "$0")"; O=$2; mkdir -p $O; rsync -a --delete $1/ $O/art/ || exit 1; rm -f moves.json; A=$O/art
r() { d=$1; shift; echo "== $d"; nice -n 5 v/bin/python syene.py $O/$d --art $A --jobs 24 "$@" 2>&1 | tail -3; }
c() { v/bin/python compare.py $O/$1.mp4 "${@:2}"; }
r all; c all --one $O/all; [ -e $O/plain/0191.png ] || { r plain --version plain; c plain --one $O/plain; }; c side $O/plain $O/all "the Phase 1 list" "with the four"
r hdr --hdr; c hdr --hdr $O/hdr; rm -r $O/hdr
for v in no-depth no-lens no-blur no-hdr; do r $v --version $v; done; [ -e $O/no-finish/0191.png ] || r no-finish --version no-finish
r figures-blurred --shutter all; r encoded --mix encoded; v/bin/python crops.py $O x $O/sheet.jpg; echo DONE
