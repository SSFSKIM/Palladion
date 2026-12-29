# One tool for each state of the engine, and the films' packages: ARMS="base:<commit> kept:<commit> joined:<commit> once:<commit>". From a clean
# checkout, and off the card; films_arms.sh then times them in turns: devcloud run --gpu --alone --after <job>:build/arms --after <job>:build/n3pack
set -e
A=$PWD/build/arms; mkdir -p $A
cmake --preset release > /dev/null
[ -d build/n3pack ] || { cmake --build --preset release --target palladion palladiond pld-ir > build.log 2>&1; bash perf/workloads/debris/films_pack.sh; }
for one in $ARMS; do
  git rm -rq --cached cpp; rm -rf cpp; git checkout -q ${one#*:} -- cpp
  cmake --build --preset release --target pld-frame-stages > build.log 2>&1 || { grep -A6 "error:" build.log | head; exit 1; }
  mkdir -p $A/${one%%:*}; cp build/release/bin/pld-frame-stages $A/${one%%:*}/
done
