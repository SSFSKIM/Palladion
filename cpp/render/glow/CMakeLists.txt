# cpp/render/glow/ — owner C5 (3D light): what gives off light lights the scene.
add_library(pld_glow_layout INTERFACE)
target_include_directories(pld_glow_layout INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_glow_layout INTERFACE pld_cells_layout)
pld_library(pld_render_glow SOURCES src/shining.cpp src/node.cpp src/light.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_render_cells pld_render_rays pld_view3d pld_glow_layout DEPS pld_glow_shaders pld_exprnodes_layout pld_render_context pld_render_materials pld_rows pld_shapes pld_ir)
# The same cells on the processor, which the kernels are held to.
pld_library(pld_glow_testing SOURCES testing/cells.cpp PUBLIC_DEPS pld_glow_layout DEPS pld_ir)
target_include_directories(pld_glow_testing PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testing" PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/src")
pld_test(pld_glow_test SOURCES tests/cells_test.cpp DEPS pld_glow_testing pld_ir)
pld_test(pld_glow_gpu_test SOURCES tests/glow_gpu_test.cpp
  DEPS pld_render_glow pld_glow_testing pld_render_rays pld_rows pld_shapes pld_rays_check_shaders pld_exprnodes pld_loop_engine pld_gpu_trace pld_gpu_testkit pld_ir_build LABELS gpu)
target_include_directories(pld_glow_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/rays/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
set_tests_properties(pld_glow_gpu_test PROPERTIES TIMEOUT 600)
