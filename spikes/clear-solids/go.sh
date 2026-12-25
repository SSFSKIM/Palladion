# go.sh ALIAS COMMAND...: sends the sources to ~/clear-solids/src on ALIAS and runs on.sh there, apart from the connection; prints its log. NAME: the log's name
h=$1; shift; here=$(cd "$(dirname "$0")" && pwd); f=$here/../film-light; n=${NAME:-go$$}; S="timeout 100 ssh -o ConnectTimeout=60 $h"
# A login that asks for a hand must not be tried again and again: three tries, then stop.
again() { k=$((k+1)); [ $k -lt 3 ] || { echo "$h doesn't answer"; exit 1; }; sleep 5; }
k=0; until $S 'mkdir -p clear-solids/{src,stage,out,log}' < /dev/null; do again; done
k=0; until rsync -az --timeout=200 $f/{light.cpp,gpu.h,scene.slang,light.slang,film.slang,kept.slang,one.slang,mirrored.slang,engine_lamps.slang,kernel.sh,lobe_table.txt,judge.py} "$here"/*.{slang,cpp,sh,txt,py} "$here"/../../cpp/render/frame/colour/agx_film_contrast.spi1d "$here"/../../perf/tools/hold_clocks.sh $h:clear-solids/src/; do again; done
c=$(printf '%s' "$*" | base64 | tr -d '\n')
k=0; until $S "cd clear-solids && rm -f log/$n.done && echo $c | base64 -d > log/$n.sh && (setsid nohup bash -c 'NAME=$n LIMIT=$LIMIT BEHIND=$BEHIND TIMED=$TIMED AHEAD=$AHEAD CORES=$CORES bash src/on.sh \"\$(cat log/$n.sh)\" > log/$n 2>&1; echo \$? > log/$n.done' > /dev/null 2>&1 < /dev/null &)" < /dev/null; do again; done
# One connection that waits there, and no second try: a loop of logins is not wanted.
timeout ${WAIT:-590} ssh -o ConnectTimeout=60 -o ServerAliveInterval=30 $h "cd clear-solids; while [ ! -e log/$n.done ]; do sleep 2; done; grep -v '^queue:' log/$n; echo exit \$(cat log/$n.done)" < /dev/null
