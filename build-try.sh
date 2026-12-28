set -u
cmake --preset release > /tmp/cm.$$ 2>&1 || { tail -20 /tmp/cm.$$; exit 2; }
cmake --build --preset release -j 16 --target pld-frame-stages > /tmp/cb.$$ 2>&1; rc=$?; echo "build $rc"; [ $rc = 0 ] || { grep -E "error|FAILED" /tmp/cb.$$ | head -20; exit $rc; }
rm -rf build/one; mkdir -p build/one; cp build/release/bin/pld-frame-stages build/one/
