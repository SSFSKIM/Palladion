# Layers in the world (C4): what a frame reads of them, and the nodes that lay them down.
pld_library(pld_world2d_frame SOURCES src/world.cpp PUBLIC_DEPS pld_coverage2d_frame pld_graph pld_scene)
pld_library(pld_world2d SOURCES src/node.cpp src/lens.cpp DEPS pld_world2d_shaders PUBLIC_DEPS pld_world2d_frame pld_coverage2d_node pld_graph pld_gpu pld_render_context)
pld_test(pld_world2d_frame_test SOURCES tests/world_test.cpp DEPS pld_world2d_frame)
# On a GPU: whole frames against sums by hand, their pictures and their times.
add_executable(pld-world2d tests/world_frames.cpp)
target_compile_options(pld-world2d PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-world2d PRIVATE pld_world2d pld_coverage2d_world_reference pld_motion_composite pld_loop_outputs pld_loop_residency pld_gpu_testkit pld_scene pld_ir_build)
set_target_properties(pld-world2d PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
