grep -qs "CMAKE_HOME_DIRECTORY:INTERNAL=$PWD$" build/thread-sanitize/CMakeCache.txt || rm -rf build/thread-sanitize
cmake --preset thread-sanitize > /dev/null && cmake --build --preset thread-sanitize --target pld_package_source_test > build.log 2>&1 || { grep -A6 "error:" build.log | head -30; tail -5 build.log; exit 1; }
export TSAN_OPTIONS=second_deadlock_stack=1:history_size=4
export TSAN_OPTIONS=second_deadlock_stack=1:history_size=4
T=$(find build/thread-sanitize -name pld_package_source_test -type f | head -1); $T --gtest_filter="PackageTest.OnePicture*" --gtest_repeat=5 > tsan.log 2>&1; echo exit $?; grep -c "WARNING: ThreadSanitizer" tsan.log; grep -v "^\[" tsan.log | head -70 | cut -c1-400; tail -5 tsan.log
