set -e
grep -qF "$PWD/build" build/release/CMakeCache.txt 2>/dev/null || rm -rf build/release
cmake --preset release > /dev/null
G=$(sed -n "s/^pld_graph_test(\([a-z_0-9]*\).*/\1/p" cpp/graph/CMakeLists.txt cpp/graph/check/CMakeLists.txt)
C=$(sed -n "s/^pld_test(\([a-z_0-9]*\).*/\1/p" cpp/render/coverage2d/CMakeLists.txt cpp/render/coverage2d/*.cmake)
O="pld_overlay2d_test pld_exprnodes_test pld_loop_output_test pld_loop_mix_test pld_loop_trace_test pld_loop_finish_test pld_package_source_test"
ninja -C build/release graph-check pld-graph pld-n5-compose pld-n5-compose-times $G $C $O > b.log 2>&1 || { grep -E "error:|FAILED" -A8 b.log | cut -c1-240 | head -60; exit 1; }
tail -1 b.log
set +e
R=$(echo $G $C $O pld_graph_check_script_test pld_graph_check_opens_test | tr " " "|")
PALLADION_SELF_CHECK=1 ctest --test-dir build/release -j 8 -LE gpu -R "^($R)" --output-on-failure > t.log 2>&1; r=$?
grep -E "Failure|FAILED|\*\*\*" -A4 t.log | cut -c1-300 | head -60; tail -8 t.log | cut -c1-200; exit $r
