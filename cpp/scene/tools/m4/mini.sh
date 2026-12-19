#!/bin/bash
# N1's scene-values-timed gate job on the mini (ci/jobs.d/n1.toml): the timed batch with the mini's links per head.
#   mini.sh <out dir>
# prep.sh (build, bytecode, packages, and the order-file links mini_links names), then batch.sh over every block at
# the mini's load gate, with the links mini_links names: the release link with three rounds as its seeds, or the
# seeded order-file links. The run's rows, log and tables are copied to <out dir> (no package and no binary).
set -u
cd "$(dirname "$0")/../../../.." || exit 1
OUT=$1; mkdir -p "$OUT"
bash cpp/scene/tools/m4/prep.sh build bytecode packages orderfile > "$OUT/prep.txt" 2>&1 || { tail -20 "$OUT/prep.txt"; exit 1; }
set -- $(grep -v '^#' cpp/scene/tools/m4/mini_links)
case "${1:-}" in
  release) export M4_LINKS=build/release/bin/pld-scene M4_SEEDS="1 2 3" ;;
  orderfile) shift; export M4_LINKS=build/orderfile/seeds/s%s/pld-scene M4_SEEDS="$*" ;;
  *) echo "mini_links names neither release nor orderfile"; exit 2 ;;
esac
export RUN=mini-$(date -u +%Y%m%dT%H%M%SZ) M4_LOAD_MAX=${M4_LOAD_MAX:-4}
bash cpp/scene/tools/m4/batch.sh; rc=$?
R=.m4/runs/$RUN
# The record of a booked run: a copy or a table that fails fails the job, whatever the batch did.
cp "$R"/*.json "$R"/*.tsv "$R"/log "$R"/done "$R"/stamps-*.txt "$OUT/" || { echo "mini: copying $R failed"; [ $rc != 0 ] || rc=1; }
python3 cpp/scene/tools/m4/table.py "$R" > "$OUT/table.md" 2> "$OUT/rejected.txt" || { echo "mini: table.py failed"; cat "$OUT/rejected.txt"; [ $rc != 0 ] || rc=1; }
exit $rc
