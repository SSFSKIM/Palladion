# cpp/render/shapes/ — engine.shapes: meshes whose points are data over time, posed at a frame's moments (C5; package.fbs
# SampledMesh).

# How a frame's lie in their products: header-only, for the graph's builder and every reader. Its users link pld_scene.
add_library(pld_shapes_layout INTERFACE)
target_include_directories(pld_shapes_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

# Coarser versions of a mesh as lists over its own points, for copies of it: no more than geometry.
pld_library(pld_shapes_coarser SOURCES src/coarser.cpp PUBLIC_DEPS pld_shapes_layout)

pld_library(pld_shapes
  SOURCES src/faces.cpp src/node.cpp
  DEPS pld_shapes_shaders pld_eval
  PUBLIC_DEPS pld_shapes_layout pld_ir pld_graph pld_gpu pld_scene pld_render_context pld_loop_residency)

pld_test(pld_coarser_test SOURCES tests/coarser_test.cpp DEPS pld_shapes_coarser)
pld_test(pld_shapes_test SOURCES tests/block_test.cpp tests/refusal_test.cpp DEPS pld_shapes)
# What the node writes against the same on the processor.
pld_test(pld_shapes_gpu_test SOURCES tests/shapes_gpu_test.cpp DEPS pld_shapes pld_gpu_testkit pld_motion_composite LABELS gpu)
target_include_directories(pld_shapes_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_shapes_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
