# cpp/render/overlay2d/ — C12 N4's 2D nodes (plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-2d-nodes.md): today's
# Tier 0 as engine.overlay2d on the GPU layer. Production links cpp/gpu, cpp/graph, cpp/scene, the shared frame
# context and Tier 0's CPU targets, and never cpp/rhi (checked below at configure time); only the identity harness
# links the oracle's recording half and cpp/rhi.

pld_library(pld_overlay2d
  SOURCES src/adapter.cpp src/cost.cpp src/frame_data.cpp src/node.cpp
  DEPS pld_overlay2d_shaders
  PUBLIC_DEPS pld_graph pld_gpu pld_render_tier0 pld_scene pld_render_context)

# The production link closure (the plan's Constraints, "No dependency on the old interface in production"): at the end
# of the configure, when every target exists, each production target's link libraries are walked and the configure
# fails, naming the path, if pld_rhi is reached.
set(PLD_OVERLAY2D_PRODUCTION pld_overlay2d CACHE INTERNAL "")
include("${CMAKE_CURRENT_SOURCE_DIR}/link_closure.cmake")
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL pld_overlay2d_link_closure)

pld_test(pld_overlay2d_test
  SOURCES tests/adapter_test.cpp tests/boundary_test.cpp tests/calibrate_plan_test.cpp tests/cost_test.cpp tests/fragment_bound_test.cpp tests/node_test.cpp tests/purity_test.cpp tests/wmath_test.cpp
  DEPS pld_overlay2d pld_overlay2d_shaders pld_overlay2d_control_shaders pld_render_tier0_overlay pld_motion_composite
       pld_gpu_trace pld_gpu_testkit pld_perf_pdl pld_graph_calibrate_io)
target_include_directories(pld_overlay2d_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
# The refit's round trip and refusals run the tool itself (calibrate_plan_test.cpp).
target_compile_definitions(pld_overlay2d_test PRIVATE PLD_OVERLAY2D_REFIT="$<TARGET_FILE:pld-overlay2d-refit>")
add_dependencies(pld_overlay2d_test pld-overlay2d-refit)
target_compile_definitions(pld_overlay2d_test PRIVATE PLD_GRAPH_CALIBRATE_REFIT="$<TARGET_FILE:graph-calibrate-refit>")
add_dependencies(pld_overlay2d_test graph-calibrate-refit)
# The sealed sitting the table's ceiling is checked against (cost_test.cpp).
target_compile_definitions(pld_overlay2d_test PRIVATE PLD_OVERLAY2D_CALIBRATION="${CMAKE_CURRENT_SOURCE_DIR}/calibration")
# The check's own negative control: a toy configure whose root reaches pld_rhi fails, naming the path.
add_test(NAME pld_overlay2d_link_closure_test
  COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/link_closure_test.sh" "${CMAKE_COMMAND}"
          "${CMAKE_CURRENT_SOURCE_DIR}/link_closure.cmake")

# The adapter's standing proof over packages (D4): every frame of every package given, per logical step, against
# overlay_lists(to_snapshot(d)) at each wide-tile width. Run by tests/strips_corpus.py (the gate job's CPU part).
# The CPU refit of the calibration sitting from its artifact (tests/refit_tool.cpp): cost.cpp's apple_tile row is
# committed only from its output, never from the sitting's own print.
add_executable(pld-overlay2d-refit tests/refit_tool.cpp)
target_compile_options(pld-overlay2d-refit PRIVATE -Wall -Wextra)
target_include_directories(pld-overlay2d-refit PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(pld-overlay2d-refit PRIVATE pld_overlay2d pld_render_tier0_overlay pld_graph_calibrate_io)
set_target_properties(pld-overlay2d-refit PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-overlay2d-strips tests/strips_tool.cpp)
target_compile_options(pld-overlay2d-strips PRIVATE -Wall -Wextra)
target_include_directories(pld-overlay2d-strips PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(pld-overlay2d-strips PRIVATE pld_overlay2d pld_render_tier0_overlay pld_perf_pdl)
set_target_properties(pld-overlay2d-strips PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# D4's corpus proof in `unit` (no GPU), with this build directory's tools: every supported scene built through the
# daemon's build job, and every frame's display lists compared bit for bit at 1 and 8 steps. The adapter makes the list
# alone; the strips built from it, at any width, are the builder's, one function given both lists, so they are compared
# at one frame in eight and one width in turn (adapter_test.cpp compares its fixtures' at all four). Under a sanitizer
# one frame in eight is read: the faults it looks for show on a path's first walk. A scene whose narration is not in the
# host's blob store is skipped by name, with its reason printed (the driver's policy).
find_program(PALLADION_PYTHON3 python3 REQUIRED)
set(_pld_strips_every 1)
if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  set(_pld_strips_every 8)
endif()
add_test(NAME pld_overlay2d_strips_corpus
  COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/strips_corpus.py" --build "${CMAKE_BINARY_DIR}"
          --out "${CMAKE_CURRENT_BINARY_DIR}/strips-corpus" --steps 1,8 --widths 8,16,32,64 --strips-every 8
          --every ${_pld_strips_every}
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(pld_overlay2d_strips_corpus PROPERTIES
  ENVIRONMENT "PYTHONUNBUFFERED=1;PALLADION_DAEMON=$<TARGET_FILE:palladiond>" TIMEOUT 1800)
# The job script against stubs: every case once per executor, overrides cleared, every scene on mac and l4.
add_test(NAME pld_overlay2d_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_test.sh")

# The identity harness (D13a, D21's forced cut, the poison test, the negative controls): a GPU executable run through
# cpp/gpu/testkit/run_battery.sh by the n4-2d job, never a host-default ctest. It alone links the oracle (cpp/rhi).
add_executable(pld-overlay2d-check tests/check_gpu_test.cpp)
target_compile_options(pld-overlay2d-check PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld-overlay2d-check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(pld-overlay2d-check PRIVATE pld_overlay2d pld_overlay2d_control_shaders pld_render_tier0_gpu
  pld_render_tier0_overlay pld_motion_composite pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard pld_perf_pdl)
set_target_properties(pld-overlay2d-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The frame-level harness (D13b, D13c, N3's reuse property): built beside #402's test-only control only (this
# integration branch); a GPU executable run through cpp/gpu/testkit/run_battery.sh, never a host-default ctest.
add_executable(pld-overlay2d-frames tests/frames_gpu_test.cpp)
target_compile_options(pld-overlay2d-frames PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld-overlay2d-frames PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-overlay2d-frames PRIVATE pld_overlay2d pld_overlay2d_control_shaders pld_render_tier0_gpu
  pld_render_tier0_overlay pld_motion_composite pld_motion_reference pld_render_frame_testing pld_gpu_testkit
  pld_loop_outputs pld_loop_output_reference pld_loop_present_shaders GTest::gtest_main pld_gpu_test_guard pld_perf_pdl)
set_target_properties(pld-overlay2d-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The calibration sitting and its judge (D21: apple_tile's row from measurement): a GPU executable run through
# cpp/gpu/testkit/run_battery.sh by the n4-2d-sweep and n4-2d-judge jobs (check.sh's sweep and judge harnesses), never a
# host-default ctest. It links N3's test-only dispatch timing and calibration (graph/check: run_times, measure_point,
# calibrate_cost, judge_runs; take.h and frame_admit.h, private to its directory) and writes no timing or fit of its own.
add_executable(pld-overlay2d-sweep tests/sweep_gpu_test.cpp)
target_compile_options(pld-overlay2d-sweep PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld-overlay2d-sweep PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${CMAKE_SOURCE_DIR}/cpp/graph/check")
target_link_libraries(pld-overlay2d-sweep PRIVATE pld_overlay2d pld_overlay2d_control_shaders pld_render_tier0_gpu
  pld_render_tier0_overlay pld_motion_composite pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard pld_perf_pdl
  pld_graph_dispatch_timing pld_graph_calibrate_io)
set_target_properties(pld-overlay2d-sweep PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
