#!/bin/bash
# In a pool job, from the checkout's root inside tools/env: builds everything, runs the CPU tests the change can reach, keeps the shaders' texts.
set -uo pipefail
J=${1:?cores} T=${2:-tests}; rm -rf relaxed.out; mkdir -p relaxed.out
cmake --preset release > relaxed.out/configure.log 2>&1 || { tail -20 relaxed.out/configure.log; exit 1; }
nice cmake --build --preset release -j "$J" > relaxed.out/build.log 2>&1 || { grep -nE "error:|FAILED|pld_shaderc:" relaxed.out/build.log | head -40; exit 1; }
echo "built $(tail -1 relaxed.out/build.log | cut -c1-120)"
(cd build/release/shaders && find . -name "*.spv" | sort | xargs sha256sum) > relaxed.out/spv.sha256
(cd build/release && find shaders -name "*.gen.cpp" -o -name "*.metal" -not -path "*/kernels/*") > relaxed.out/texts.list
tar -C build/release -czf relaxed.out/texts.tgz -T relaxed.out/texts.list
echo "$(wc -l < relaxed.out/spv.sha256) SPIR-V modules, texts $(du -h relaxed.out/texts.tgz | cut -f1), relaxed texts $(cd build/release; grep -l 'math_mode(relaxed)' $(grep metal$ ../../relaxed.out/texts.list) | wc -l)"
echo "== spv"; sed 's/^\(.\{16\}\)[^ ]* */\1 /' relaxed.out/spv.sha256; echo "== end spv"
mkdir -p relaxed.out/small; [[ -f final_msl.py ]] && { python3 final_msl.py build/release/shaders relaxed.out/final; tar -C relaxed.out -cJf relaxed.out/small/final.txz final; }
[[ $T == none ]] && exit 0
ctest --preset release -LE gpu -j "$J" --timeout 1500 --output-on-failure > relaxed.out/ctest.log 2>&1; rc=$?
grep -n -A60 "Failed  \|\*\*\*" relaxed.out/ctest.log | cut -c1-240 | head -160; tail -25 relaxed.out/ctest.log
python3 -m pytest -q -n "$J" -p no:cacheprovider > relaxed.out/pytest.log 2>&1; pc=$?; echo "== python"; grep -E "^(FAILED|ERROR)" relaxed.out/pytest.log | cut -c1-250 | head -30; tail -3 relaxed.out/pytest.log
echo "ctest $rc, python $pc"; exit $((rc || pc))
