#!/usr/bin/env bash
# Remote side only. PDL studies expect both fixtures in a git archive on stdin.
set -euo pipefail
[[ $PWD == "$HOME/c1/pq-render-research" ]]
export PALLADION_RUNTIME_DIR="$PWD/.probe-runtime"
export TMPDIR="$PALLADION_RUNTIME_DIR"
guard() {
  cat /proc/loadavg
  df -Pk .
  awk 'NR==1 && $1<28 { ok=1 } END { if(!ok) exit 75 }' /proc/loadavg
  awk '$1=="MemAvailable:" { print; ok=($2>=8388608 && $3=="kB") }
       END { if(!ok) exit 75 }' /proc/meminfo
  df -Pk . | awk 'NR==2 && $4<2097152{exit 75}'
}
guard
mkdir -m 700 "$PALLADION_RUNTIME_DIR"
files=()
if [[ ${1:-shot} != observe_check && ${1:-shot} != joint ]]; then
  tar -x -C "$TMPDIR" spikes/s1/data/W-math.pdl spikes/s1/data/W-illus.pdl
  files=("$TMPDIR/spikes/s1/data/W-math.pdl" "$TMPDIR/spikes/s1/data/W-illus.pdl")
  [[ $(wc -c < "${files[0]}") == 3807260 && $(wc -c < "${files[1]}") == 4878292 ]]
  sha256sum "${files[@]}"
fi
ulimit -c 0
ulimit -v 1048576
ulimit -t 240
c++ --version | head -1
guard
case ${1:-shot} in
  shot|finite|peel|actors|lattice|winding|observe_check|exposure|channel|front|cursor|phase|cut|impact|ranked|joint|field|slab|fraction|replay|camera|atlas|shield|zoom|affine|box|rigid|phases|dwell|eligibility|chains|boundaries) source=${1:-shot} ;;
  *) exit 2 ;;
esac
c++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra "perf/pq_shot/$source.cpp" -o "$TMPDIR/probe"
guard
exec "$TMPDIR/probe" "${files[@]}"
