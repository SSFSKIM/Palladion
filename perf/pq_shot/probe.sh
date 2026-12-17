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
includes=()
if [[ ${1:-shot} != observe_check && ${1:-shot} != joint ]]; then
  helpers=()
  if [[ ${1:-shot} == atmosphere || ${1:-shot} == residual ]]; then
    helpers=(spikes/s1/common/{pdl.h,samples.h} spikes/s1/reference/engine.hpp spikes/s1/proto/src/resolve_cpu.cpp)
  elif [[ ${1:-shot} == support || ${1:-shot} == push || ${1:-shot} == blank ]]; then
    helpers=(spikes/s1/common/{pdl.h,samples.h} spikes/s1/reference/engine.hpp)
    if [[ $1 == blank ]]; then
      helpers+=(spikes/s1/proto/src/{resolve_cpu.cpp,filter_plan.h,strips.h})
    fi
  fi
  tar -x -C "$TMPDIR" spikes/s1/data/W-math.pdl spikes/s1/data/W-illus.pdl "${helpers[@]}"
  files=("$TMPDIR/spikes/s1/data/W-math.pdl" "$TMPDIR/spikes/s1/data/W-illus.pdl")
  [[ $(wc -c < "${files[0]}") == 3807260 && $(wc -c < "${files[1]}") == 4878292 ]]
  sha256sum "${files[@]}"
  if [[ ${1:-shot} == atmosphere || ${1:-shot} == residual ]]; then
    # Standalone numerical helpers only, from trusted git archive 5197ba019.
    ref="$TMPDIR/spikes/s1/reference"
    { sed -n '14,17p;20,290p;776,807p' "$ref/engine.hpp"; echo '}'; } > "$ref/sample.h"
    sed -n '13,18p;295,318p' "$TMPDIR/spikes/s1/proto/src/resolve_cpu.cpp" > "$ref/kernel.h"
    sed -n '23,51p' cpp/render/tier0/src/gpu_resolve.cpp > "$ref/round.h"
    includes=(-iquote "$ref")
    export REF_THREADS=1
  elif [[ ${1:-shot} == support || ${1:-shot} == push || ${1:-shot} == blank ]]; then
    ref="$TMPDIR/spikes/s1/reference"
    { sed -n '14,17p;20,290p;448,549p;776,807p' "$ref/engine.hpp"; echo '}'; } > "$ref/sample.h"
    if [[ $1 == blank ]]; then
      proto="$TMPDIR/spikes/s1/proto/src"
      { sed -n '28,41p' "$proto/strips.h"
        sed -n '9,30p' "$proto/filter_plan.h"
        sed -n '13,18p;295,358p' "$proto/resolve_cpu.cpp"
      } > "$ref/stored.h"
      sed -n '23,51p' cpp/render/tier0/src/gpu_resolve.cpp > "$ref/round.h"
    fi
    includes=(-iquote "$ref")
    export REF_THREADS=1
  fi
fi
ulimit -c 0
ulimit -v 1048576
ulimit -t 240
c++ --version | head -1
guard
case ${1:-shot} in
  shot|finite|peel|actors|lattice|winding|observe_check|exposure|channel|front|cursor|phase|cut|impact|ranked|joint|field|slab|fraction|replay|camera|atlas|shield|zoom|affine|box|rigid|phases|dwell|eligibility|chains|boundaries) source=${1:-shot} ;;
  atmosphere|residual|support|push|blank) source=$1 ;;
  *) exit 2 ;;
esac
c++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra "${includes[@]}" "perf/pq_shot/$source.cpp" -o "$TMPDIR/probe"
guard
exec "$TMPDIR/probe" "${files[@]}"
