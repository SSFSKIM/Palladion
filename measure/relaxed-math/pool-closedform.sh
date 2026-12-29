#!/bin/bash
# The closed forms on a Linux GPU, from the branch's checkout. Prints the two jobs' numbers; the second's frames go to the mini by cf-wait.sh, which reads its number from job-cf.
#   pool-closedform.sh            queue both jobs in the pool
#   pool-closedform.sh build|run  what they do there
set -uo pipefail
case ${1:-} in
build)
  rm -rf relaxed.out; mkdir -p relaxed.out/bin relaxed.out/lib; cmake --preset release > relaxed.out/configure.log 2>&1 || exit 1
  nice cmake --build --preset release -j 16 --target pld-loop-closedform > relaxed.out/build.log 2>&1 || { grep -nE "error:|FAILED|pld_shaderc:" relaxed.out/build.log | head; exit 1; }
  cp build/release/bin/pld-loop-closedform relaxed.out/bin/; ldd build/release/bin/pld-loop-closedform | awk '$3 ~ /palladion-deps|build\/release/{print $3}' | xargs -I{} cp -L {} relaxed.out/lib/;;
run)  # the program looks for its colour files where the compile store's object was made: each workspace that it names gets them for the run
  mkdir -p build/release/bin; cp relaxed.out/bin/* build/release/bin/; export LD_LIBRARY_PATH=$PWD/relaxed.out/lib; made=()
  for R in $(grep -aoE "/[a-z]+/[a-z]+/\.local/share/devcloud-pool/ws/ws[0-9]+/Palladion" relaxed.out/bin/pld-loop-closedform | sort -u); do
    D=$R/cpp/render/frame/colour; [[ -e $D ]] || { mkdir -p "$(dirname "$D")" && cp -r cpp/render/frame/colour "$D" && made+=("$D"); }; done
  build/release/bin/pld-loop-closedform --out relaxed.out/frames; rc=$?
  for d in ${made[@]+"${made[@]}"}; do rm -rf "$d"; rmdir -p --ignore-fail-on-non-empty "$(dirname "$d")" 2>/dev/null; done
  exit $rc;;
*)
  cp "$0" relaxed-cf.sh
  B=$(devcloud run --cores 16 --gb 24 --limit 1h --name "n2 relaxed: closed forms, build" --out relaxed.out/bin --out relaxed.out/lib --detach -- 'tools/bootstrap >/dev/null && tools/env bash relaxed-cf.sh build' 2>/dev/null | head -1)
  K=$(devcloud run --gpu --gpu-gb 4 --cores 4 --gb 8 --limit 20m --name "n2 relaxed: closed forms, L4" --after "$B:relaxed.out/bin" --after "$B:relaxed.out/lib" --out relaxed.out/frames --detach -- 'tools/bootstrap >/dev/null && tools/env bash relaxed-cf.sh run' 2>/dev/null | head -1)
  rm relaxed-cf.sh; echo "build $B, run $K";;
esac
