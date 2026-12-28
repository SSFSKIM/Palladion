set -e
grep -qF "$PWD/build" build/release/CMakeCache.txt 2>/dev/null || rm -rf build/release
tools/env cmake --preset release > /dev/null
tools/env cmake --build --preset release > b.log 2>&1 || { grep -E "error:|FAILED" -A8 b.log | cut -c1-240 | head -60; exit 1; }
tail -1 b.log
set +e
tools/env ctest --preset release -LE gpu > t.log 2>&1; c=$?
grep -E "Failure|\*\*\*|Failed|SEGV" -A4 t.log | cut -c1-300 | head -80; tail -12 t.log | cut -c1-200; echo "ctest exit $c"
PALLADION_REQUIRE_PLD_IR=1 PALLADION_REQUIRE_TYPESET_TOOL=1 tools/env python3 -m pytest -q -n auto > p.log 2>&1; p=$?
grep -E "^(FAILED|ERROR)" p.log | cut -c1-300 | head -40; tail -5 p.log | cut -c1-300; echo "pytest exit $p"
exit $((c+p))
