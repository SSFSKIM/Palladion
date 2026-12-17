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
libs=()
if [[ ${1:-} == spans || ${1:-} == patch || ${1:-} == dual || ${1:-} == stream || ${1:-} == admit ]]; then
  target=dual
  flags=(-DPQ_SHEET -DPQ_DUAL)
  sed -n '/^namespace {$/,/^StripBuilder::StripBuilder(/p' "$t/src/strips.cpp" | sed \
    -e '$d' -e 's/StripBuilder::Impl/Observe/' -e 's/explicit Impl(/explicit Observe(/' \
    -e '/^struct Observe {/a\  Map* map=nullptr;' \
    -e '/^    \/\/ pass 2: sweep/i\    if(map) map->counts(R,s.counts);' \
    -e '/^      if (tmask) {/i\      if(map \&\& !tmask) map->allow(y0/4,tile,it.paint);' >build/pq-dual.inc
  grep -q 'map->counts' build/pq-dual.inc
  grep -q 'map->allow' build/pq-dual.inc
fi
if [[ ${1:-} == admit ]]; then
  target=admit
  b3=$(printf "%s\n" "$CMAKE_PREFIX_PATH" | tr : '\n' | grep '/blake3-')
  flags+=(-DPQ_STORE -I"$b3/include")
  libs=("$b3/lib/libblake3.a")
fi
if [[ ${1:-} == stream || ${1:-} == patch || ${1:-} == spans ]]; then
  flags+=(-DPQ_STREAM)
  target=stream
  if [[ ${1:-} == patch ]]; then target=patch; flags+=(-DPQ_PATCH); fi
  if [[ ${1:-} == spans ]]; then
    target=spans
    flags+=(-DPQ_PATCH -DPQ_SPANS -Iperf/tools/pdl/include perf/tools/pdl/src/pdl.cpp)
  fi
  r=$t/src/resolve.cpp
  echo "5b4644483f2641dbb663fd6c10450364619aafb4bc6854c9ccd0ebc2e52dc3c0  $r" | sha256sum --check --status
  sed -n '13,142p' "$r" >build/pq-pixel.inc
  sed -n '168,204p' "$r" | sed -e 's/fb.paints\[w0 >> 16\]/paints[ci]/' \
    -e 's/fb.data\[dbase + off + /data[ci][/g' >build/pq-apply.inc
  sed -n '206,220p' "$r" >build/pq-store.inc
fi
clang++-20 "${flags[@]}" -std=c++23 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -pthread \
  -Icpp/curve/include -I"$t/include" -I"$t/src" -Ibuild "$d/point.cpp" \
  cpp/curve/src/{flatten,path}.cpp "$t"/src/{strips,resolve,thread_pool,coverage,pattern}.cpp "${libs[@]}" -o "build/$target"
