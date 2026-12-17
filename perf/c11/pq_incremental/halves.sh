#!/usr/bin/env bash
set -euo pipefail
mkdir -p build
d=perf/c11/pq_incremental
target=halves
source=halves
if [[ ${1:-} == schedule ]]; then target=schedule; source=schedule; fi
if [[ ${1:-} == mixed || ${1:-} == anchor || ${1:-} == blank ]]; then
  target=$1
  source=mixed
fi
args=()
if [[ $target == anchor || $target == blank ]]; then
  args=(-DPQ_ANCHOR)
  if [[ $target == blank ]]; then args=(-DPQ_BLANK); fi
  echo "5b4644483f2641dbb663fd6c10450364619aafb4bc6854c9ccd0ebc2e52dc3c0  cpp/render/tier0/src/resolve.cpp" | sha256sum --check --status
  sed -n '15,141p' cpp/render/tier0/src/resolve.cpp >build/pq-fragments.inc
  sed -n '164,216p' cpp/render/tier0/src/resolve.cpp >build/pq-lane.inc
fi
t=cpp/render/tier0
r=$t/src/gpu_resolve.cpp
echo "66543536590e58510f5ad5e7ccf413b74a60f7c7f36f8fb15e1b5dc62b452af2  $r" | sha256sum --check --status
sed -n '/^uint16_t to_half(/,/^float from_half(/p; /^float from_half(/,/^}/ { /^float from_half(/!p; }' "$r" >build/pq-half.inc
clang++-20 "${args[@]}" -std=c++23 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -pthread \
  -Icpp/curve/include -I"$t/include" -I"$t/src" -Iperf/tools/pdl/include -Ibuild \
  "$d/$source.cpp" perf/tools/pdl/src/pdl.cpp cpp/curve/src/{flatten,path}.cpp \
  "$t"/src/{strips,resolve,thread_pool,coverage,pattern}.cpp -o "build/$target"
