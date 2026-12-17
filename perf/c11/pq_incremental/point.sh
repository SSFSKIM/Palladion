#!/usr/bin/env bash
set -euo pipefail
mkdir -p build
d=perf/c11/pq_incremental
t=cpp/render/tier0
clang++-20 -std=c++23 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -pthread \
  -Icpp/curve/include -I"$t/include" -I"$t/src" -Ibuild "$d/point.cpp" \
  cpp/curve/src/{flatten,path}.cpp "$t"/src/{strips,resolve,thread_pool,coverage,pattern}.cpp -o build/point
