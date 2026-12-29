# cpp/render/rows/ — engine.rows: the values of every row of a package's tables, on the GPU (C5; package.fbs Table, Copies).
# Where its result lies, header-only, for who reads it. Its users link pld_eval and pld_graph.
add_library(pld_rows_layout INTERFACE)
target_include_directories(pld_rows_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

pld_library(pld_rows
  SOURCES src/rows.cpp src/node.cpp
  DEPS pld_rows_shaders pld_render_package
  PUBLIC_DEPS pld_rows_layout pld_eval pld_exprnodes pld_graph pld_gpu pld_render_context pld_loop_residency)

# What the GPU works out against eval/tables.h's own values, and the node's passes on the trace device.
pld_test(pld_rows_gpu_test SOURCES tests/rows_gpu_test.cpp
  DEPS pld_rows pld_ir_build pld_gpu_testkit pld_eval_testing pld_motion_composite pld_daemon_build pld_render_package LABELS gpu)
target_compile_options(pld_rows_gpu_test PRIVATE "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld_rows_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests"
                                                     "${CMAKE_SOURCE_DIR}/cpp/render/exprnodes/tests")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_rows_gpu_test PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
