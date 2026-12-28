# Light inside things: what a body that light wanders in keeps of it.
pld_library(pld_inside_places SOURCES src/places.cpp)
pld_test(pld_inside_places_test SOURCES tests/places_test.cpp DEPS pld_inside_places)
pld_library(pld_inside SOURCES src/body.cpp src/shares.cpp PUBLIC_DEPS pld_inside_places pld_graph pld_ir DEPS pld_inside_shaders pld_render_context)
pld_test(pld_inside_gpu_test SOURCES tests/shares_gpu_test.cpp DEPS pld_inside pld_render_sky pld_sky_check_shaders pld_view3d_raster_outputs pld_loop_outputs pld_loop_output_reference
  pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_testkit pld_gpu_trace LABELS gpu)
target_include_directories(pld_inside_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/sky/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
