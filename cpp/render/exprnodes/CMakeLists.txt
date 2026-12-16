# cpp/render/exprnodes/ — C12 N4's expression nodes (plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-2d-nodes.md, D15
# to D19 and D21's expression half): today's expression pre-pass as engine.expr_surface on the GPU layer. Production
# links cpp/gpu, cpp/graph, cpp/scene, the shared frame context and the RHI-free half of pld_render_expr, and never
# cpp/rhi (checked at configure time with overlay2d's production targets); only the identity harness links today's
# Prepass and cpp/rhi.

# The form's layout (D16), for every consumer: header-only, on abi.h's constants alone (no GPU, no prepass.h, no RHI).
add_library(pld_exprnodes_layout INTERFACE)
target_include_directories(pld_exprnodes_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include"
                                                         "${CMAKE_SOURCE_DIR}/cpp/render/expr/include")

pld_library(pld_exprnodes
  SOURCES src/kind.cpp src/cost.cpp src/package.cpp src/frame_data.cpp src/kernels.cpp src/emit_spirv.cpp src/node.cpp
  DEPS pld_exprnodes_shaders
  PUBLIC_DEPS pld_exprnodes_layout pld_render_expr_core pld_graph pld_gpu pld_scene pld_render_context)

# The production link closure (the plan's Constraints): walked at the end of the configure with overlay2d's
# (cpp/render/overlay2d/link_closure.cmake), failing the configure, naming the path, if pld_rhi is reached.
set(PLD_OVERLAY2D_PRODUCTION "${PLD_OVERLAY2D_PRODUCTION};pld_exprnodes;pld_exprnodes_layout" CACHE INTERNAL "")

# The six calibration fits apart from any device (tests/calibrate_fit.h): the specs the sitting, the refit and the
# recovery test share, on N3's calibration artifact. pld-exprnodes-refit <artifact dir | artifact>...: the CPU refit of
# a sitting (n4-expr-calibrate's calibrate-artifacts/), the only source of a Calibrated row.
add_library(pld_exprnodes_calibrate_fit STATIC tests/calibrate_fit.cpp)
target_include_directories(pld_exprnodes_calibrate_fit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(pld_exprnodes_calibrate_fit PUBLIC pld_exprnodes pld_graph_calibrate_io)
add_executable(pld-exprnodes-refit tests/refit_main.cpp)
target_compile_options(pld-exprnodes-refit PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-exprnodes-refit PRIVATE pld_exprnodes_calibrate_fit)
set_target_properties(pld-exprnodes-refit PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The CPU and trace-device tests (no GPU): the kind, the form and its layout against today's Prepass, the package, the
# fragment, sizes, CPU work, pushed blocks and declared uses, the cut, the generated modules and kernels.
pld_test(pld_exprnodes_test
  SOURCES tests/layout_test.cpp tests/kind_test.cpp tests/cost_test.cpp tests/kernels_test.cpp tests/node_test.cpp
          tests/provisional_test.cpp tests/loops_test.cpp tests/calibrate_test.cpp tests/calibrate_sweep.cpp tests/consumer_test.cpp tests/size_test.cpp
  DEPS pld_exprnodes pld_exprnodes_shaders pld_exprnodes_control_shaders pld_render_expr_gpu pld_gpu_trace
       pld_gpu_testkit pld_eval_testing pld_motion_composite pld_graph_dispatch_timing pld_graph_calibrate
       pld_exprnodes_calibrate_fit)
target_include_directories(pld_exprnodes_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests"
                                                      "${CMAKE_SOURCE_DIR}/cpp/render/expr/src")
target_compile_definitions(pld_exprnodes_test PRIVATE "PLD_SPIRV_VAL=\"${PLD_SPIRV_VAL}\""
                                                      "PLD_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\"")

# The GPU-quiet guard of check.sh's timed modes (gpu_quiet.sh), with stubs for ioreg, ps and mark.sh.
add_test(NAME pld_exprnodes_gpu_quiet_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/gpu_quiet_test.sh")
# check.sh's calibrate wiring (timed(), the guard's two reads, REFUSED and the refit) in a stand-in checkout of stubs.
add_test(NAME pld_exprnodes_check_calibrate_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_calibrate_test.sh")

# The identity harness (D19, D21's forced cut, the negative controls): a GPU executable run through
# cpp/gpu/testkit/run_battery.sh by the n4-2d job, never a host-default ctest. It alone links today's Prepass (cpp/rhi).
add_executable(pld-exprnodes-check tests/check_gpu_test.cpp tests/calibrate_sweep.cpp)
target_compile_options(pld-exprnodes-check PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld-exprnodes-check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(pld-exprnodes-check PRIVATE pld_exprnodes pld_exprnodes_control_shaders pld_render_expr_gpu
  pld_gpu_testkit pld_eval_testing pld_motion_composite pld_graph_dispatch_timing pld_graph_calibrate pld_exprnodes_calibrate_fit
  GTest::gtest_main
  pld_gpu_test_guard)
set_target_properties(pld-exprnodes-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
