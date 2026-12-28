#!/bin/bash
# On the mini, from its queue: the branch itself, built whole, and the checks that can see Metal's 3D pixels.
# mini-tests.sh queue | build | first (closed forms, FD15, the films' pictures) | rest (battery, views, loop) | suites
set -uo pipefail
R=~/c1/n2-relaxed-tests D=~/c1/n2-relaxed.d/tests Q=~/.local/bin/mini-run N="Palladion C12 N2: relaxed math, the branch"
cd "$R" || exit 1; mkdir -p "$D"
line() { cd ~; nohup "$Q" --name "$N, $2" "${@:3}" -- bash "$D/mini-tests.sh" "$1" >> "$D/$1.out" 2>&1 < /dev/null & }
lined() { case $1 in
  build) line build "build" --ahead 3 --limit 70 --cores 6 --gb 7;;
  first) line first "closed forms, the bound to the L4, and all films' pictures" --ahead 3 --limit 55 --cores 5 --gb 8 --gpu;;
  rest) line rest "battery, views and the loop under validation" --ahead 3 --limit 60 --cores 9 --gb 8 --gpu;;
  suites) line suites "the GPU suites, and those that fail beside the base's build" --ahead 3 --limit 60 --cores 9 --gb 8 --gpu;;
esac; }
want() { [[ $(cat .pld-sync-commit) == "$(cat "$D/want")" ]] || { echo "the checkout is of another commit than $D/want"; exit 1; }; }
built() {
  want; [[ -f $D/built && $(cat "$D/built") == "$(cat .pld-sync-commit)" ]] && return
  pgrep -f "tests/mini-tests.sh build" > /dev/null || { echo "no build, and none in line"; exit 1; }
  echo "not built yet: lined up again"; sleep 60; lined "$1"; exit 0
}
step() {  # name command...
  local name=$1 rc; shift; local out="$O/$name"; rm -rf "$out"; mkdir -p "$out"
  "$@" > "$out/log.txt" 2>&1; rc=$?; echo "$name: exit $rc" | tee -a "$O/summary.txt"
}
E=tools/env O=$D/results-$(cut -c1-10 "$D/want")
export PALLADION_GATE_HOST=mac PALLADION_RUNTIME_DIR=$D/runtime; mkdir -p "$O"; mkdir -p -m 700 "$PALLADION_RUNTIME_DIR"
M="MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert"  # Metal's two checking tools one after the other: together they refuse the larger kernels
case ${1:-} in
queue) want; for j in build first rest suites; do lined $j; sleep 2; done; tail -qn1 "$D"/{build,first,rest,suites}.out;;
build)
  want; rm -f "$D/built"; A=$(cat "$D/want")
  tools/env bash -c 'cmake --preset release >/dev/null && nice cmake --build --preset release -- -j 6' > "$D/build.log" 2>&1 || { grep -nE "error:|FAILED|pld_shaderc:" "$D/build.log" | head; exit 1; }
  echo "$A" > "$D/built"; echo "built $A";;
first)
  built first
  step pipelines-shaders $E env MTL_SHADER_VALIDATION=1 build/release/bin/pld-source-pipelines
  step pipelines-api $E env $M build/release/bin/pld-source-pipelines
  step closedform-shaders $E env MTL_SHADER_VALIDATION=1 build/release/bin/pld-loop-closedform --out "$O/closedform-shaders/frames"
  step closedform $E env $M build/release/bin/pld-loop-closedform --out "$O/closedform/frames"
  step closedform-tier0 $E env $M PALLADION_2D=tier0 build/release/bin/pld-loop-closedform --out "$O/closedform-tier0/frames"
  n=0; for f in "$D"/frames-new/l4/*.png; do name=$(basename "$f"); a=(--profile within-1); [[ $name == *.areas.png || ! -f $f ]] && continue; [[ $name == c9-lit-sphere.png ]] && a=(--max-code 8 --max-fraction-over 1:0.0001); n=$((n + 1))
    $E build/release/bin/pld-compare image "$O/closedform/frames/frames/$name" "$f" "${a[@]}" > "$O/one.txt" 2>&1 || { echo "== $name"; tail -3 "$O/one.txt"; }; done > "$O/closedform-against.txt" 2>&1
  echo "FD15: $n closed-form frames against the L4's: $(grep -c '^==' "$O/closedform-against.txt") outside the bound" | tee -a "$O/summary.txt"
  bash "$D/../mini-turns.sh" pictures 2>&1 | tee "$O/pictures.txt"; echo "first done";;
rest)
  built rest
  step battery $E env PALLADION_BATTERY_EXECUTORS=metal cpp/gpu/testkit/run_battery.sh build/release/cpp/gpu/tests/pld_gpu_battery "$O/battery/out"
  step toolchain $E python3 -m pytest -q -p no:cacheprovider tools/shaders/tests/test_pld_gpu_shaderc.py
  for k in pixels tail cycle learn forecast capacity policy colour regions requested; do step "view3d-$k" $E bash cpp/render/view3d/check.sh build/release/bin/pld-view3d-pixels "$O/view3d-$k/out" "$k"; done
  for k in loop_check film_check chunk_check output_check worker_check; do step $k $E python3 cpp/media/tests/$k.py --out "$O/$k/out"; done
  $E build/release/bin/palladion daemon stop --wait 30 > /dev/null 2>&1
  step classroom $E env $M python3 cpp/render/source/tests/classroom.py hardware "$O/classroom/out"
  step classroom-hd $E env $M python3 cpp/render/source/tests/classroom.py hardware "$O/classroom-hd/out" --full-hd
  step outputs $E cpp/render/loop/check_outputs.sh build/release/cpp/render/loop "$O/outputs/out"
  find "$O" -name "*.mkv" -o -name "*.rgba" -o -name "*.mp4" | tr '\n' '\0' | xargs -0 rm -f
  echo "rest done";;
suites)
  built suites; mkdir -p "$O/again"
  step gpu-suites $E env PALLADION_REQUIRE_GPU=1 ctest --preset release -L gpu -j1 --timeout 900
  grep -oE "^[[:space:]]+[0-9]+ - \S+ \(" "$O/gpu-suites/log.txt" | awk '{print $3}' > "$D/failed"; echo "failed: $(tr '\n' ' ' < "$D/failed")" | tee -a "$O/summary.txt"
  [[ -s $D/failed ]] && { step again $E python3 "$D/../suites.py" "$D/failed" "$O/again-logs" "$PWD" ~/c1/54-landing; cat "$O/again/log.txt"; }
  echo "suites done";;
esac
