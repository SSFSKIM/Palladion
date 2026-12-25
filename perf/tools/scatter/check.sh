#!/bin/bash
# check.sh: compiles every kernel on the L4's processor, and builds the places of a scene ($1), so that a turn in the line isn't lost on a typing mistake
H=${H:-palladion-l4-spot}; cd "$(dirname "$0")"; rsync -a --exclude 'gen_*' --exclude __pycache__ *.py *.slang *.sh $H:3d-scatter/src/ 2>&1 | grep -v mux
ssh $H 'cd ~/3d-scatter/src; C=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/*/bin/slangc ~/.local/share/palladion-deps/linux-x86_64/*/*/bin/slangc 2>/dev/null | head -1); [ -z "$C" ] && C=$(find ~/.local/share/palladion-deps -name slangc -type f | head -1)
c() { nice $C $1.slang -entry $2 -stage compute -target spirv -profile spirv_1_5 "${@:3}" -o /tmp/3dsc.spv 2>&1 | grep -A4 -i "error" | head -20; }
c frame csView -DVIEW=1; for e in csLight csWalk csShade; do c frame $e; done; c ways csPlain; for e in csAdd csSpread csScreen csAddThrough; do c detail $e; done; c kept csRows -DBUILD=1; c kept csFine -DBUILD=1; for e in csBare csSpots csGroups csExchange; do c kept $e; done; c kept csRead -DREAD=1.5; c kept csThrough -DREAD=1.5 -DTHROUGH=1; for e in csKey csLevel csPut csDown csUp csPutUp; do c fast $e; done; c fast csDown -DFULL=1; rm -f /tmp/3dsc.spv'" 
[ -z '$1' ] || nice ../venv/bin/python -c \"
import scenes, kept, types, time, numpy as np
for n in '$1'.split(','):
    S = scenes.Scene(n)
    for i, t in enumerate(S.things):
        if t.mfp: T0 = time.time(); k = kept.Kept(types.SimpleNamespace(S=S), i, relief=True); print(n, t.name, k.n, 'places', round(k.d * 1e3, 3), 'mm (', *(np.percentile(k.r, (5, 50, 95)) * 1e3).round(2), ') seen', round(k.seen.mean(), 2), 'area', round(k.area.sum(), 5), 'groups', k.nlev, round(time.time() - T0, 1), 's')
\"" 2>&1 | grep -v 'mux_c\|ControlS\|up after'
