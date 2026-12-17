#!/usr/bin/env bash
set -euo pipefail
mkdir -p build
d=perf/c11/pq_incremental
t=cpp/render/tier0
echo "96f91d62aaef09d822225f6aaa4cc7501b826b44427d6023db89ad5df8cdf878  $t/src/strips.cpp" | sha256sum --check --status
sed -n '/^namespace {$/,/^  void touched_tiles(/p' "$t/src/strips.cpp" | sed \
  -e '$d' -e '/^double now_ms()/,/^}/d' -e 's/StripBuilder::Impl/Probe/' \
  -e 's/explicit Impl(/explicit Probe(/' >build/pq-pieces.inc
echo '};' >>build/pq-pieces.inc
target=point
flags=()
if [[ ${1:-} == sheet ]]; then target=sheet; flags=(-DPQ_SHEET); fi
if [[ ${1:-} == reach ]]; then target=reach; flags=(-DPQ_REACH cpp/curve/src/stroke.cpp); fi
if [[ ${1:-} == dual ]]; then
  target=dual
  flags=(-DPQ_SHEET -DPQ_DUAL)
  sed -n '/^namespace {$/,/^StripBuilder::StripBuilder(/p' "$t/src/strips.cpp" | sed \
    -e '$d' -e 's/StripBuilder::Impl/Observe/' -e 's/explicit Impl(/explicit Observe(/' \
    -e '/^struct Observe {/a\  Map* map=nullptr;' \
    -e '/^    \/\/ pass 2: sweep/i\    if(map) map->counts(R,s.counts);' \
    -e '/^      if (tmask) {/i\      if(map \&\& !tmask) map->allow(y0/4,tile);' >build/pq-dual.inc
  grep -q 'map->counts' build/pq-dual.inc
  grep -q 'map->allow' build/pq-dual.inc
fi
clang++-20 "${flags[@]}" -std=c++23 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -pthread \
  -Icpp/curve/include -I"$t/include" -I"$t/src" -Ibuild "$d/point.cpp" \
  cpp/curve/src/{flatten,path}.cpp "$t"/src/{strips,resolve,thread_pool,coverage,pattern}.cpp -o "build/$target"
