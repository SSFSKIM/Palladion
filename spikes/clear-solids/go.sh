# go.sh ALIAS COMMAND...: sends the sources to ~/clear-solids/src on ALIAS and runs on.sh there, apart from the connection; prints its log. NAME: the log's name
h=$1; shift; here=$(cd "$(dirname "$0")" && pwd); f=$here/../film-light; n=${NAME:-go$$}; S="timeout 100 ssh -o ConnectTimeout=60 $h"
# A login that asks for a hand must not be tried again and again: three tries, then stop.
again() { k=$((k+1)); [ $k -lt 3 ] || { echo "$h doesn't answer"; exit 1; }; sleep 5; }
k=0; until $S 'mkdir -p clear-solids/{src,stage,out,log}' < /dev/null; do again; done
k=0; until rsync -a --timeout=60 $f/{light.cpp,gpu.h,scene.slang,light.slang,film.slang,kept.slang,one.slang,mirrored.slang,engine_lamps.slang,kernel.sh,lobe_table.txt,judge.py} "$here"/*.{slang,cpp,sh,txt,py} "$here"/../../cpp/render/frame/colour/agx_film_contrast.spi1d $h:clear-solids/src/; do again; done
c=$(printf '%s' "$*" | base64 | tr -d '\n')
k=0; until $S "cd clear-solids && rm -f log/$n.done && echo $c | base64 -d > log/$n.sh && (setsid nohup bash -c 'NAME=$n LIMIT=$LIMIT BEHIND=$BEHIND bash src/on.sh \"\$(cat log/$n.sh)\" > log/$n 2>&1; echo \$? > log/$n.done' > /dev/null 2>&1 < /dev/null &)" < /dev/null; do again; done
k=0; while :; do r=$($S "test -e clear-solids/log/$n.done && echo done || echo runs" 2>/dev/null) || r=; case $r in done) break;; runs) k=0; sleep 10;; *) again;; esac; done
k=0; until $S "cat clear-solids/log/$n; echo exit \$(cat clear-solids/log/$n.done)"; do again; done
