# cpp/render/rows/ — engine.rows: the values of every row of a package's tables, on the GPU (C5; package.fbs Table, Copies).
pld_library(pld_rows
  SOURCES src/rows.cpp src/node.cpp src/drawing.cpp src/dispatch.cpp
  DEPS pld_rows_shaders
  PUBLIC_DEPS pld_eval pld_exprnodes pld_graph pld_gpu pld_render_context pld_loop_residency pld_render_package pld_shapes)

pld_test(pld_row_drawing_test SOURCES tests/drawing_test.cpp DEPS pld_rows)

# What the GPU works out against eval/tables.h's own values, and the node's passes on the trace device.
add_executable(pld_rows_gpu_test tests/rows_gpu_test.cpp)
target_compile_options(pld_rows_gpu_test PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_include_directories(pld_rows_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests"
                                                     "${CMAKE_SOURCE_DIR}/cpp/render/exprnodes/tests")
target_link_libraries(pld_rows_gpu_test PRIVATE pld_rows pld_ir_build pld_gpu_testkit pld_eval_testing pld_motion_composite GTest::gtest_main pld_gpu_test_guard)

pld_test(pld_rows_dispatch_test SOURCES tests/dispatch_test.cpp DEPS pld_rows)
