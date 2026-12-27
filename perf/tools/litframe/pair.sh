#!/usr/bin/env bash
# Queue-sized turns: take the other films while there is room in this turn.
set -eu
export PALLADION_RUNTIME_DIR=$PWD/rt PALLADION_REQUIRE_GPU=1 PLD_SIZE=$1
mkdir -p -m700 "$PALLADION_RUNTIME_DIR"
shift
batch=("$@" hub_gear down_landscape after_rain saddle lens_aperture reading_room before_play container_port)
room() { if ((SECONDS > 492)); then exit 0; fi; }
run() {
  local dir="$1-$PLD_SIZE" film=$2 bin=$3 range=$4
  shift 4
  mkdir -p "$dir"
  [[ ! -e "$dir/$film.ok" && ! -e "$dir/$film.failed" ]] || return 0
  room
  local limit=$((555-SECONDS))
  if ((limit>150)); then limit=150; fi
  echo "$dir/$film"; date -u
  if timeout --foreground "$limit" env "$@" ./"$bin" "pk80/${film%_sharp}.pldn" "$dir/$film.jsonl" "$range" >"$dir/$film.log" 2>&1; then
      touch "$dir/$film.ok"
  else
      echo "failed $dir/$film"
      if ((limit==150)); then touch "$dir/$film.failed"; fi
  fi
  tail -10 "$dir/$film.log"
}
if [[ $PLD_SIZE == 1920x1080 ]]; then
  for film in "${batch[@]}"; do
    run control "$film" control 60-3800/360 PLD_DUAL=1 PLD_COMPILE=1 PLD_WARM=15
    run sample "$film" sample 60-3800/360 PLD_DUAL=1 PLD_COMPILE=1 PLD_WARM=15 PLD_ANSWERS=1
    run rate "$film" control 60-3800/360 PLD_LOOP=1
  done
else
  for film in "${batch[@]}"; do
    run control "$film" control 60-3800/720 PLD_DUAL=1 PLD_COMPILE=1 PLD_WARM=15
    run sample "$film" sample 60-3800/720 PLD_DUAL=1 PLD_COMPILE=1 PLD_WARM=15 PLD_ANSWERS=1
  done
fi
if [[ -x ./hold ]]; then
  for film in down_landscape hub_gear container_port hub_gear_sharp after_rain; do
    args=(PLD_STEPS=8)
    if [[ "$film" = *_sharp ]]; then args=(PLD_STEPS=1); fi
    for exe in now held; do
      if [[ $exe == held ]]; then args+=(PLD_HOLD=1); fi
      run "$exe" "$film" hold 60-3800/720 PLD_DUAL=1 PLD_WARM=15 PLD_VIEWS=1 "${args[@]}"
    done
  done
fi
