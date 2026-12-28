# py.sh: the Python suite, over a build of this tree
mkdir -p c4; tools/env cmake --preset release > /dev/null; tools/env ninja -C build/release -k 0 -j 16 > c4/b.log 2>&1 || { grep -A12 "FAILED:" c4/b.log | cut -c1-400 | head -60; exit 1; }
tools/env python3 -m pytest -q -n 16 > c4/t.log 2>&1; tail -40 c4/t.log | cut -c1-300
