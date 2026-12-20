#!/bin/bash
# A before/after comparison in one sitting (C12's writer, 2026-12-16): a batch.sh block on two heads' links,
# interleaved by seed (odd seeds: before first; even: after first), each arm one batch.sh run per seed, so every row is
# batch.sh's own. From the checkout root inside tools/env, on a host held to it alone; reads both heads' links,
# prepared untimed beforehand (shuffle.sh in each checkout). The resident-pin row's curve is the threads block (the
# default: camera_grid and vertex_form, 20 laps); C3's #506 is the prod block with its tunables arm.
#   PAIR=<name> BEFORE_LINKS=<template> BEFORE_COMMIT=<commit> AFTER_LINKS=<template> AFTER_COMMIT=<commit>
#   [M4_BLOCKS=threads] [PAIR_SEEDS="1 2 3"] [M4_PKGS=...] [M4_THREAD_LAPS=20] [M4_TUN_BLOCKS=... M4_TUN_PKGS=...]
#   [SLICE_END=HH:MM:SS] bash cpp/scene/tools/m4/pair.sh
# Each arm's runs are .m4/runs/<PAIR>-<arm>-s<seed>; read with table.py over one arm's runs, and the per-lane curve
# with lanes.py over both (threads), or pair.py over both (any block's production and N1 figures, after / before). The done-marker .m4/runs/<PAIR>.done carries every run's exit status.
set -u
cd "$(dirname "$0")/../../../.." || exit 1
: "${PAIR:?}" "${BEFORE_LINKS:?}" "${BEFORE_COMMIT:?}" "${AFTER_LINKS:?}" "${AFTER_COMMIT:?}"
SYNCED=$(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD)
export M4_BLOCKS=${M4_BLOCKS:-threads} M4_THREAD_LAPS=${M4_THREAD_LAPS:-20}
if [ -z "${M4_PKGS:-}" ] && [ "$M4_BLOCKS" = threads ]; then export M4_PKGS="camera_grid vertex_form"; fi
D=.m4/runs/$PAIR.done; rm -f "$D"; rc_all=0
arm() {  # arm <before|after> <seed>
  local links commit
  if [ "$1" = before ]; then links=$BEFORE_LINKS commit=$BEFORE_COMMIT; else links=$AFTER_LINKS commit=$AFTER_COMMIT; fi
  RUN=$PAIR-$1-s$2 M4_SEEDS=$2 M4_LINKS=$links M4_COMMIT=$SYNCED M4_LINKS_COMMIT=$commit \
    bash cpp/scene/tools/m4/batch.sh > /dev/null 2>&1
  local rc=$?; echo "$1 s$2 rc=$rc" >> "$D.part"; [ $rc = 0 ] || rc_all=1
}
rm -f "$D.part"
for s in ${PAIR_SEEDS:-1 2 3}; do
  if [ $((s % 2)) = 1 ]; then arm before "$s"; arm after "$s"; else arm after "$s"; arm before "$s"; fi
done
{ cat "$D.part"; echo "rc=$rc_all"; } > "$D"; rm -f "$D.part"
exit $rc_all
