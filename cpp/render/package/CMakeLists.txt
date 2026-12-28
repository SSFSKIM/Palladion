# cpp/render/package/ — C12 N6: a package's own shaders as nodes of a frame's graph (the plan
# docs/doperpowers/plans/2026-12-11-p1-c12-n6-package-shaders.md, M3). They were compiled when the package was built; the
# engine registers their code over its own kinds when the package opens, by the route expression surfaces take
# (cpp/render/exprnodes), and nothing here compiles any.
pld_library(pld_render_package SOURCES src/package.cpp src/node.cpp src/fields.cpp src/held.cpp src/rows.cpp
  PUBLIC_DEPS pld_graph pld_gpu pld_scene pld_render_context pld_render_pictures DEPS pld_render_map pld_shaderc_code pld_shaderc_messages pld_fields_shaders)

# Its scene is built as an author's is. Those of PackageGpu draw it: on lavapipe, a Linux GPU or Metal.
pld_test(pld_render_package_test SOURCES tests/package_test.cpp DEPS pld_render_package pld_daemon_build pld_shaderc pld_shaderc_code pld_eval_testing pld_motion_composite pld_gpu_testkit
  LABELS gpu)
target_include_directories(pld_render_package_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
# Rows by a shader, whose kernel is run on buffers alone.
pld_test(pld_render_rows_test SOURCES tests/rows_test.cpp DEPS pld_render_package pld_shaderc pld_motion_composite pld_gpu_testkit LABELS gpu)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_render_package_test pld_render_rows_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()

# shader-cost: what an author's shader takes of a GPU against what the builder counts for it. By hand, in no gate.
add_executable(shader-cost tests/shader_cost.cpp)
target_include_directories(shader-cost PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/check")
target_link_libraries(shader-cost PRIVATE pld_graph_check pld_shaderc pld_shaderc_code pld_gpu_testkit)
# rows-cost: the same of a call that gives rows.
add_executable(rows-cost tests/rows_cost.cpp)
target_include_directories(rows-cost PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/check")
target_link_libraries(rows-cost PRIVATE pld_graph_check pld_render_package pld_shaderc pld_shaderc_code pld_gpu_testkit)
