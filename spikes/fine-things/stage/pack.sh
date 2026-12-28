#!/bin/bash
# pack.sh < lines "<name> VAR=value ...": packages of ${SCRIPT:-stage.py}, by the engine in ~/fine-things/engine, into ~/fine-things/packages/<name>
cd "$(dirname "$0")"; D=$HOME/fine-things/engine; eval "$($D/tools/env --print)"; R=$D/build/release; H=$HOME/fine-things
export PALLADION_DAEMON=$R/bin/palladiond PALLADION_RUNTIME_DIR=$H/run-pack PALLADION_CACHE_DIR=$H/cache PALLADION_DAEMON_IDLE_EXIT=20 PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH PYTHONPATH=$PWD:$PYTHONPATH FINE_DATA=$H/data
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
mkdir -p -m700 $PALLADION_RUNTIME_DIR
while read -r o v; do [ -n "$o" ] || continue
  rm -rf $H/packages/$o; mkdir -p $H/packages/$o; env $v bash -c 'python3 ${SCRIPT:-stage.py} --build --out '$H/packages/$o > $H/packages/$o/log 2>&1 < /dev/null || tail -4 $H/packages/$o/log | cut -c1-500
  ls -la $H/packages/$o/*.pldn | cut -c20-
done
