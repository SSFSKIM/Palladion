# cpp/render/shapes/ — engine.shapes: meshes whose points are data over time, posed at a frame's moments (C5; package.fbs
# SampledMesh).

# How a frame's lie in their products: header-only, for the graph's builder and every reader. Its users link pld_scene.
add_library(pld_shapes_layout INTERFACE)
target_include_directories(pld_shapes_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

pld_library(pld_shapes
  SOURCES src/faces.cpp src/node.cpp
  DEPS pld_shapes_shaders pld_eval
  PUBLIC_DEPS pld_shapes_layout pld_ir pld_graph pld_gpu pld_scene pld_render_context pld_loop_residency)

pld_test(pld_shapes_test SOURCES tests/block_test.cpp DEPS pld_shapes)
