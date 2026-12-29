#!/bin/bash
# DIR=<worktree> build.sh plain|timing NAME "TARGETS" "THEN" [devcloud flags]: that worktree built in the pool, `timing` with the two patches that print each pass's and each pipeline's time
# (never committed), then THEN; the binaries come out in sc-out/
K=$1; N=$2; T=$3; C=$4; shift 4; D=$(cd "$(dirname "$0")" && pwd)
cd "$DIR" || exit 1
b() { base64 < $D/$1.py | tr -d '\n'; }
P=
[ $K = timing ] && P="$P echo $(b timepatch) | base64 -d > /tmp/tp-\$\$.py; python3 -I /tmp/tp-\$\$.py .; echo $(b pipepatch) | base64 -d > /tmp/tp-\$\$.py; python3 -I /tmp/tp-\$\$.py .; rm /tmp/tp-\$\$.py;"
exec devcloud run --name "$N" --cores ${CORES:-16} --gb ${GB:-32} --out sc-out "$@" -- "$P [ -d \$HOME/.local/share/palladion-deps ] || tools/bootstrap > /dev/null 2>&1; tools/env cmake --preset release > sc-conf.log 2>&1 || { tail -30 sc-conf.log; exit 1; }; tools/env ninja -C build/release -k 0 -j \$DEVCLOUD_CORES $T > sc-build.log 2>&1; r=\$?; grep -A6 ' error: \|error\[\|pld_shaderc:\|undefined reference\|ninja: error' sc-build.log | cut -c1-300 | head -60; tail -1 sc-build.log | cut -c1-200; [ \$r = 0 ] || exit \$r; rm -rf sc-out; mkdir -p sc-out; for f in \$(find build/release -type f -perm -u+x \( -name palladiond -o -name palladion -o -name pld-shaderc -o -name 'pld_view3d_*test' \) -newer sc-conf.log); do cp \$f sc-out/; done; ls -la sc-out; $C"
