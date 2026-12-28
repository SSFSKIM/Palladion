# cpu.sh: every test that needs no card; what fails is said with its output
mkdir -p c3; tools/env cmake --preset release > /dev/null; tools/env ninja -C build/release -k 0 -j 16 > c3/b.log 2>&1 || { grep -A12 "FAILED:" c3/b.log | cut -c1-400 | head -60; exit 1; }
tools/env ctest --test-dir build/release -LE "gpu|reference" -j 16 --output-on-failure > c3/t.log 2>&1; tail -12 c3/t.log; grep -B12 "^\[  FAILED  \].*ms)" c3/t.log | cut -c1-500 | head -120
