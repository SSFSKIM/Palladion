# build.sh: in the pool, from the checkout: the tools and the test into ts-few/bin, the seven shots as packages into ts-few/packs.
#   devcloud run --cores 8 --gb 20 --limit 1h --out ts-out --out ts-few -- "$(cat THIS)"
D=docs/doperpowers/ledgers/2026-12-28-c12-light-through-sheets
T="pld_render_sheets_gpu_test pld-clear-frames pld-clear-times pld-traced-frames pld-source-warm pld-ir"
set -o pipefail
mkdir -p ts-out
tools/env cmake --preset release > ts-out/configure.log 2>&1 || { tail -30 ts-out/configure.log; exit 1; }
tools/env ninja -C build/release -j "$DEVCLOUD_CORES" -k 0 $T > ts-out/ninja.log 2>&1; built=$?
grep -B2 -A9 -E '(error:|error\[|FAILED|fatal|undefined|error [0-9])' ts-out/ninja.log | grep -v 'clang++\|^: &&\|warning' | cut -c1-420 | head -200; tail -1 ts-out/ninja.log; echo "built $built"
[ $built = 0 ] || exit $built
R=$PWD; mkdir -p ts-few/bin ts-few/packs
for n in $(find build/release -type f -perm -u+x -name 'pld_render_sheets_gpu_test') build/release/bin/pld-clear-frames build/release/bin/pld-clear-times build/release/bin/pld-traced-frames build/release/bin/pld-source-warm build/release/cpp/ir/pld-ir; do [ -f $n ] && cp $n ts-few/bin/; done
find build/release -name 'libpld_*shared*.so' -exec cp {} ts-few/bin/ \;
for n in ts-few/bin/*; do ldd $n 2>/dev/null; done | awk '/palladion-deps/{print $3}' | sort -u | xargs -r cp -L -t ts-few/bin/
tools/env llvm-strip -g ts-few/bin/* 2>/dev/null || strip -g ts-few/bin/*
export PLD_ROOT=$R PYTHONPATH=$R/python PALLADION_PLD_IR=$R/ts-few/bin/pld-ir
for n in window bare shade leaves curtain cloth cloth4; do tools/env python3 $D/trials.py $n $R/m.wire 2>&1 | tail -3; ts-few/bin/pld-ir build $R/m.wire -o ts-few/packs/$n.pldn 2>&1 | cut -c1-300; done
ls -la ts-few/packs ts-few/bin | cut -c20-120
