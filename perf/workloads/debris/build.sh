set -e
grep -qs "CMAKE_HOME_DIRECTORY:INTERNAL=$PWD$" build/release/CMakeCache.txt || rm -rf build/release  # a tree of another checkout
cmake --preset release > /dev/null
cmake --build --preset release --target pld-frame-stages palladion palladiond pld-ir > build.log 2>&1 || { grep -n "error\|Error" build.log | head -40; tail -30 build.log; exit 1; }
tail -2 build.log
