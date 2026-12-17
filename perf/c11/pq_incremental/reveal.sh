#!/usr/bin/env bash
# From the checkout root. Private standalone instrumented side methods,
# independently linked stock curve solver as the fresh control.
set -euo pipefail
src=cpp/curve/src/stroke.cpp
echo "2038384e1d07bff051a0fe056120538e471a5c3f51fbb6192ada8290c78aae8e  $src" | sha256sum --check --status
mkdir -p build
sed -e '/^bool manim_points_equal_2d(/,$d' \
    -e 's/namespace palladion::curve {/namespace palladion::curve::reveal {/' \
    -e 's/^ private:$/ public:/' \
    -e 's/const CurveFlattener\& flattener) {/const CurveFlattener\& flattener, std::vector<size_t>\& knots) {/' \
    -e '/^        piece(cp, n);/i\        knots.push_back(poly->p.size()-1);' \
    -e '/^      step(poly, s, k/i\      cuts.push_back(pts_.size());' \
    -e '/^    if (!poly.closed) cap/i\    cuts.push_back(pts_.size());' \
    -e '/^  std::vector<V2> pts_;/a\  std::vector<size_t> cuts;' \
    "$src" >build/reveal.inc
echo '}' >>build/reveal.inc
clang++-20 -std=c++23 -O2 -Wall -Wextra -fno-fast-math -ffp-contract=off \
    -Icpp/curve/include -Ibuild perf/c11/pq_incremental/reveal.cpp \
    cpp/curve/src/{path,flatten,spline,trim,stroke}.cpp -Wl,--wrap=_Znwm -o build/reveal
