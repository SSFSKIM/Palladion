#!/bin/bash
# C3 V7 head B, the frame rule on examples/SUPPORTED (main's schema ruling (a)): each scene's wire compiled by the
# head's SDK (f7a962182, ~/c1/c3-v7-plot-reveal) and by main's (cbdcfcf9a, ~/c1/c3-v7-main-base), compared; main's
# pld-ir builds each package (the wires are compiled with no scene script as __main__, as under pytest, so the
# runner's exit hook and its project lookup stay out of it) and scans it for ParametricCurve nodes and trims at every frame. Starts below a
# one-minute load of 48 (reread every 30 s); nice 10; writes supported.done with the exit code. No build.
set -u
D=$HOME/c1/c3-v7-plot-reveal-b2
HD=$HOME/c1/c3-v7-plot-reveal
TR=$HOME/c1/c3-v7-main-base
O=$D/out-supported
finish() { echo "$1" > "$D/supported.done"; exit "$1"; }
[ "$(cat $HD/.pld-sync-commit)" = f7a962182c4541225f8e46ceb8dd498b1829303d ] || { echo "head tree moved"; finish 9; }
[ "$(cat $TR/.pld-sync-commit)" = cbdcfcf9ad2e7270d11fef2667ad36d78b821a02 ] && [ -x $TR/build/release/cpp/ir/pld-ir ] \
  && [ -x $TR/build/release/bin/pld-measure ] || { echo "main base not built"; finish 6; }
while :; do
  l=$(cut -d' ' -f1 /proc/loadavg)
  if awk "BEGIN{exit !($l<48)}"; then break; fi
  echo "$(date -u +%FT%TZ) load $l: waiting"; sleep 30
done
echo "$(date -u +%FT%TZ) start-load $l; disk $(df -BG --output=avail /home | tail -1 | tr -dc 0-9) GB free"
mkdir -p "$O"
export PALLADION_TYPESET_TOOL=$TR/build/release/bin/pld-measure
(cd "$HD" && nice -n 10 tools/env python3 -c 'import runpy, sys; sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name="wires")' "$D/poles/supported_wires.py" "$O" head) || finish 2
(cd "$TR" && nice -n 10 tools/env python3 -c 'import runpy, sys; sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name="wires")' "$D/poles/supported_wires.py" "$O" main) || finish 3
same=0
for w in "$O"/main_*.wire; do
  n=${w##*/main_}; n=${n%.wire}
  if cmp -s "$w" "$O/head_$n.wire"; then echo "$n: the head's wire equals main's"; else echo "$n: WIRES DIFFER"; same=1; fi
  nice -n 10 $TR/build/release/cpp/ir/pld-ir build "$w" -o "$O/main_$n.pldn" || finish 4
done
nice -n 10 $TR/tools/env python3 "$D/poles/supported_scan.py" $TR/build/release/cpp/ir/pld-ir "$O"/main_*.pldn || finish 5
echo "$(date -u +%FT%TZ) done"
finish $same
