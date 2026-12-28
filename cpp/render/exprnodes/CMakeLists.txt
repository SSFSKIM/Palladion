# cpp/render/exprnodes/ — C12 N4's expression nodes (plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-2d-nodes.md, D15
# to D19, D21's expression half and D23): the expression pre-pass as engine.expr_surface on the GPU layer. It links
# cpp/gpu, cpp/graph, cpp/scene, the shared frame context and the RHI-free half of pld_render_expr, and nothing here links
# cpp/rhi (of the production targets, checked at configure time with overlay2d's).

# The form's layout (D16), for every consumer: header-only, on abi.h's constants alone (no GPU, no prepass.h, no RHI);
# and where a frame's surfaces lie in it (groups.h, D23), which reads the scene's description: its users link pld_scene.
add_library(pld_exprnodes_layout INTERFACE)
target_include_directories(pld_exprnodes_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include"
                                                         "${CMAKE_SOURCE_DIR}/cpp/render/expr/include")

pld_library(pld_exprnodes
  SOURCES src/kind.cpp src/cost.cpp src/package.cpp src/frame_data.cpp src/kernels.cpp src/emit_spirv.cpp src/place.cpp src/node.cpp
  DEPS pld_exprnodes_shaders pld_render_package pld_rows_layout
  PUBLIC_DEPS pld_exprnodes_layout pld_shapes_layout pld_render_expr_core pld_graph pld_gpu pld_scene pld_render_context)

# The production link closure (the plan's Constraints): walked at the end of the configure with overlay2d's
# (cpp/render/overlay2d/link_closure.cmake), failing the configure, naming the path, if pld_rhi is reached.
set(PLD_OVERLAY2D_PRODUCTION "${PLD_OVERLAY2D_PRODUCTION};pld_exprnodes;pld_exprnodes_layout" CACHE INTERNAL "")

# The CPU and trace-device tests (no GPU): the kind, how a frame's surfaces are shared out, the form's layout, the package, the fragment, sizes, CPU work, pushed blocks and declared uses, the cut and its prices, the
# generated modules and kernels.
pld_test(pld_exprnodes_test
  SOURCES tests/layout_test.cpp tests/kind_test.cpp tests/cost_test.cpp tests/kernels_test.cpp tests/node_test.cpp
          tests/provisional_test.cpp tests/loops_test.cpp
  DEPS pld_exprnodes pld_exprnodes_shaders pld_exprnodes_control_shaders pld_gpu_trace
       pld_gpu_testkit pld_eval_testing pld_motion_composite)
target_include_directories(pld_exprnodes_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_compile_definitions(pld_exprnodes_test PRIVATE "PLD_SPIRV_VAL=\"${PLD_SPIRV_VAL}\"")
pld_source_paths(tests/provisional_test.cpp PLD_SOURCE_DIR=${CMAKE_SOURCE_DIR})

# The harness (each surface's streams against its formula on the CPU, D21's cuts, the negative controls): a GPU executable
# run through cpp/gpu/testkit/run_battery.sh by the n4-expr jobs, never a host-default ctest.
add_executable(pld-exprnodes-check tests/check_gpu_test.cpp)
target_compile_options(pld-exprnodes-check PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld-exprnodes-check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(pld-exprnodes-check PRIVATE pld_exprnodes pld_exprnodes_control_shaders
  pld_gpu_testkit pld_eval_testing pld_motion_composite GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-exprnodes-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Surfaces that read fields, stored and made in the frame: on lavapipe, a Linux GPU or Metal.
pld_test(pld_exprnodes_fields_test SOURCES tests/fields_gpu_test.cpp DEPS pld_exprnodes pld_render_package pld_daemon_build pld_eval_testing pld_motion_composite pld_gpu_testkit
  LABELS gpu)
target_include_directories(pld_exprnodes_fields_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_exprnodes_fields_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
