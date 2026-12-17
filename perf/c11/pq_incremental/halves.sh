#!/usr/bin/env bash
set -euo pipefail
mkdir -p build
d=perf/c11/pq_incremental
target=halves
if [[ ${1:-} == mixed ]]; then target=mixed; fi
t=cpp/render/tier0
r=$t/src/gpu_resolve.cpp
echo "66543536590e58510f5ad5e7ccf413b74a60f7c7f36f8fb15e1b5dc62b452af2  $r" | sha256sum --check --status
sed -n '/^uint16_t to_half(/,/^float from_half(/p; /^float from_half(/,/^}/ { /^float from_half(/!p; }' "$r" >build/pq-half.inc
clang++-20 -std=c++23 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -pthread \
  -Icpp/curve/include -I"$t/include" -I"$t/src" -Iperf/tools/pdl/include -Ibuild \
  "$d/$target.cpp" perf/tools/pdl/src/pdl.cpp cpp/curve/src/{flatten,path}.cpp \
  "$t"/src/{strips,resolve,thread_pool,coverage,pattern}.cpp -o "build/$target"
