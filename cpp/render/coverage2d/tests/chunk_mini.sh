#!/bin/bash
# THROWAWAY: the composite's prices on the Mac, on the mini. Run from beside a checkout (D is this file's directory).
#   chunk_mini.sh check    the checkout, the packages and the queue are there
#   chunk_mini.sh queue    lines up the build
#   chunk_mini.sh try      once it is built: lines up the trial under validation, beside other jobs; `times` refuses without it
#   chunk_mini.sh times    lines up the two timed stages, each alone: `prices` (it ends with the fit), then `engine`, which cuts at them
# Both from outside: what a job of the queue starts ends with it. Any error stops the stage, and the one after it refuses.
#   chunk_mini.sh dry      all stages here and now on a CPU driver: one lap, small pictures
# Results, only when a stage is whole: D/prices.jsonl, D/prices.json, D/report.txt, D/engine.jsonl.
set -Eeuo pipefail
D=$(cd "$(dirname "$0")" && pwd); R=${CHUNKS_R:-$HOME/c1/n3-mac-rates}; Q=$HOME/.local/bin/mini-run
LAPS=9; HOW=hardware; NAME="N3: the 2D composite's prices on the Mac"
STAGE=${1:-}; trap 'echo "FAILED in $STAGE at line $LINENO: the next stage refuses" >&2' ERR
die() { echo "chunk_mini: $*" >&2; exit 1; }
if [[ -n ${CHUNKS_DRY:-} ]]; then LAPS=1 HOW=cpu; fi
TOOL=build/release/bin/pld-n5-chunk-times; FIT=cpp/render/coverage2d/tests/chunk_fit.py; SELF=$D/chunk_mini.sh
FRAMES=(illustration@90 accumulation@2800 raindrop@1790 ivt@1211 orbits@2873)  # the frame of each with the most chunks at 4K

placed() {
  cd "$R" || die "no checkout at $R"
  [[ -n ${CHUNKS_DRY:-} || $(cat .pld-sync-commit) == "$(cat "$D/commit")" ]] || die "the checkout is of $(cat .pld-sync-commit), not of $(cat "$D/commit")"
  (cd "$D/packages" && shasum -a 256 -c ../packages.sha256 > /dev/null) || die "a package is missing or another"
  [[ -n ${CHUNKS_DRY:-} || ( $(uname -s) == Darwin && -x $Q ) ]] || die "not the mini, or its queue is missing"
}
line_up() {  # stage limit flags...
  local stage=$1 limit=$2; shift 2
  nohup "$Q" --name "$NAME, $stage" --limit "$limit" "$@" -- bash "$SELF" "$stage" > "$D/$stage.out" 2>&1 < /dev/null &
  sleep 3; kill -0 $! 2>/dev/null || die "the queue did not take $stage: $(tail -3 "$D/$stage.out")"
  echo "$stage is in line; its output: $D/$stage.out"
}
timed() {
  placed
  [[ -x $TOOL && $(cat "$D/built") == "$(shasum -a 256 $TOOL | cut -c1-64)" ]] || die "the program is not the one that was built"
  local v; for v in $(env | grep -oE '^(MTL|METAL)_[A-Z_]*' || true); do unset "$v"; done
  export PALLADION_GPU_NO_VALIDATION=1 PALLADION_REQUIRE_GPU=1 PALLADION_RUNTIME_DIR="$D/rt"; mkdir -p -m 700 "$D/rt"
  if [[ $HOW == cpu ]]; then export PALLADION_GPU_EXECUTOR=lavapipe; else export PALLADION_GPU_EXECUTOR=metal; fi
}
tool() {  # mode out prices scene...
  local mode=$1 out=$2 prices=$3; shift 3
  tools/env bash -c 'if [[ $PALLADION_GPU_EXECUTOR == lavapipe ]]; then export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD LD_LIBRARY_PATH=$PALLADION_LAVAPIPE_LIBRARY_PATH:${LD_LIBRARY_PATH:-}; fi; exec "$@"' - \
    "$TOOL" "$mode" "$out" $LAPS $HOW "$prices" "$@"
}
scenes() { local f; for f in "${FRAMES[@]}"; do echo "$D/packages/${f%@*}.pldn@${f#*@}"; done; }
# One count varies between the frames of a line, the others as good as held (chunk_timer.h, Layers: entries, edged, complex, batches, groups).
MADE=(layers:1,0,0,1,0 layers:1,0,0,1,0,3840,2160                                      # the axis alone
      layers:1,1,0,1,0 layers:1,1,0,1,0,3840,2160 layers:9,1,0,1,0 layers:33,1,0,1,0   # edged tiles; their entries
      layers:9,9,0,1,0                                                                 # their payload
      layers:2,0,2,1,0 layers:2,0,2,8,0 layers:34,0,2,1,0 layers:34,0,2,8,0            # complex tiles; batches; entries
      layers:2,0,2,1,0,1920,1080,1 layers:2,0,2,1,0,3840,2160 layers:2,0,2,1,0,3840,2160,1   # one dense tile beside many sparse ones, and without it
      layers:16,0,2,1,0 layers:16,0,16,1,0                                             # masks
      layers:33,1,0,1,1 layers:33,1,0,1,3 layers:33,1,0,1,8 layers:34,0,2,8,3)         # levels
IDS=(layers:1,0,0,1,0+ids layers:1,0,0,1,0,3840,2160+ids layers:9,1,0,1,0+ids layers:34,0,2,8,0+ids)  # the form that writes ids, beside its twins above
DEEP=(); HELD=()  # one tile alone, so one walk and no throughput
for n in 125 250 500 1000 2000 4000; do DEEP+=("layers:$n,0,2,8,0,16,16"); HELD+=("layers:$n,0,2,8,2,16,16"); done

case ${1:-} in
check) placed; echo "in place: $(cat "$D/commit") and $(wc -l < "$D/packages.sha256" | tr -d ' ') packages";;
queue) placed; [[ ! -e $D/build.out ]] || die "it was queued before: remove $D/*.out first"; line_up build 45 --cores 6 --gb 7;;
try) placed; [[ -s $D/built ]] || die "not built yet"; line_up trial 10 --cores 3 --gb 5 --gpu;;
trial)  # once after the build, beside other jobs: every mode under validation, two laps, on small scenes
  timed; unset PALLADION_GPU_NO_VALIDATION; export PLD_CHUNK_TRIAL=1; LAPS=2
  if [[ $HOW != cpu ]]; then export MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert; fi
  rm -rf "$D/trial" "$D/tried"; mkdir -p "$D/trial"; T=$D/trial/prices.part E=$D/trial/engine.part
  tool first "$T" - stack:0 heap:1000x3x1
  tool deep "$T" - "${DEEP[0]}" "${HELD[0]}"
  tool chunks "$T" - layers:2,0,2,1,0,640,360 layers:9,1,0,1,0,640,360 layers:33,1,0,1,3,640,360 layers:9,1,0,1,0,640,360+ids
  tools/env python3 $FIT check $LAPS "$T"
  tools/env python3 $FIT fit "$D/trial/prices.json" "$D/trial/report.txt" "$T"
  tool engine "$E" "$D/trial/prices.json" heap:1000x3x1 layers:33,1,0,1,3,640,360 layers:9,1,0,1,0,640,360+ids
  tools/env python3 $FIT check $LAPS "$E"
  tools/env python3 $FIT judge "$D/trial/prices.json" "$D/trial/report.txt" "$E"; cp "$D/commit" "$D/tried"; echo "trial: every mode ran under validation";;
times) placed; cmp -s "$D/tried" "$D/commit" || die "run the trial first (try)"; [[ -e $D/build.out && ! -e $D/prices.out ]] || die "queue the build first, and the times once"; line_up prices 35 --alone; line_up engine 20 --alone;;
build)
  placed; rm -f "$D/built"
  tools/env bash -c 'cmake --preset release > /dev/null && nice cmake --build --preset release --target pld-n5-chunk-times -- -j 6' > "$D/build.log" 2>&1 || die "not built: $(tail -5 "$D/build.log")"
  shasum -a 256 $TOOL | cut -c1-64 > "$D/built"; echo built;;
prices)
  timed; rm -f "$D"/prices.{part,jsonl,json} "$D/report.txt" "$D/engine.jsonl"
  T=$D/prices.part
  tool first "$T" - stack:0 stack:1 stack:2 stack:3 heap:1000x3x1
  tool deep "$T" - "${DEEP[@]}"
  tool deep "$T" - "${HELD[@]}"
  tool chunks "$T" - $(scenes) "${MADE[@]}" "${IDS[@]}" "$D/packages/illustration.pldn@90+ids"
  tools/env python3 $FIT check $LAPS "$T"
  tools/env python3 $FIT fit "$D/prices.json" "$D/report.txt" "$T"
  mv "$T" "$D/prices.jsonl"; echo "prices: whole";;
engine)
  timed; [[ -s $D/prices.jsonl && -s $D/prices.json ]] || die "the prices are not there"
  rm -f "$D"/engine.{part,jsonl}; T=$D/engine.part
  tool engine "$T" "$D/prices.json" $(scenes) stack:0 stack:1 stack:2 stack:3 heap:1000x3x1 layers:33,1,0,1,0,3840,2160 layers:34,0,2,8,0,3840,2160 "$D/packages/illustration.pldn@90+ids"
  tools/env python3 $FIT check $LAPS "$T"
  tools/env python3 $FIT judge "$D/prices.json" "$D/report.txt" "$T"
  mv "$T" "$D/engine.jsonl"; echo "engine: whole";;
dry) export CHUNKS_DRY=1; for s in build trial prices engine; do /usr/bin/env bash "$SELF" $s; done; echo "dry: all stages ran";;
*) die "check, queue, times, build, prices, engine or dry";;
esac
