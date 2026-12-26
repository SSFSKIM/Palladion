#!/bin/bash
# cost.sh pack <lines> | time <lines>: packages of stage.py's lines (<name> VAR=value ...), then the milliseconds of their frames by pass.
cd "$(dirname "$0")"; mkdir -p packs; D=${ENGINE:-$HOME/c1/things-52b}; eval "$($D/tools/env --print)"; R=$D/build/release
export PALLADION_DAEMON=$R/bin/palladiond PALLADION_RUNTIME_DIR=/tmp/things-rt PALLADION_CACHE_DIR=$HOME/things/cache PALLADION_DAEMON_IDLE_EXIT=60 PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH
export PYTHONPATH=$PWD:$PYTHONPATH; L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
mkdir -p -m700 $PALLADION_RUNTIME_DIR
while read -r o v; do [ -n "$o" ] || continue
  if [ "$1" = pack ]; then
    env $v SECONDS_=1 python3 stage.py --at 0 --size 320x180 --out packs/$o > packs/$o.log 2>&1 < /dev/null; p=$(find packs/$o -name '*.pldn' | head -1); [ -n "$p" ] && mv "$p" packs/$o.pldn; ls -la packs/$o.pldn 2>&1 | cut -c20-; rm -rf packs/$o
  else
    for s in ${STEPS:-8 1}; do PLD_WARM=${WARM:-2} timeout 120 $R/bin/pld-sky-times packs/$o.pldn ${FRAMES:-10-25} ${WH:-1920 1080} $s < /dev/null > packs/$o-$s.json 2> packs/$o-$s.err
      python3 - "$o" $s packs/$o-$s <<'P'
import json, sys
n, s, f = sys.argv[1:]
try:
    d = json.loads([x for x in open(f + ".json") if x.startswith("{")][-1])
    print(f"{n:14} {s} steps  {d['ms']:7.2f} ms  slowest {d['slowest'][1]}  ", {k.split('.')[-1]: round(v[0], 2) for k, v in sorted(d["nodes"].items(), key=lambda kv: -kv[1][0])[:9]})
except Exception as e:
    print(n, s, "FAILED", e, open(f + ".err").read()[-300:])
P
    done; fi; done
