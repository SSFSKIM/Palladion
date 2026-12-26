#!/usr/bin/env bash
set -eu
export PALLADION_RUNTIME_DIR="$PWD/rt" PALLADION_REQUIRE_GPU=1
mkdir -p "$PALLADION_RUNTIME_DIR" "$1-$2"
chmod 700 "$PALLADION_RUNTIME_DIR"
export PLD_WARM=15 PLD_SIZE="$2"
for f in "${@:3}"; do
   echo "$f"; date -u
   ./"$1" pk80/"$f".pldn "$1-$2"/"$f".jsonl 60-3800/"${STRIDE:-120}"
done
