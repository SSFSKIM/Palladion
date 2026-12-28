# cpp/render/traced/ — owner C12: all the light of a view, by paths followed to their end.
pld_library(pld_render_traced SOURCES src/traced.cpp src/frame.cpp src/arrived.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_view3d pld_render_rays pld_render_package DEPS pld_render_materials pld_render_met pld_traced_shaders pld_light pld_render_context pld_render_shadows pld_exprnodes pld_rows pld_shapes)
target_include_directories(pld_render_traced PUBLIC "${CMAKE_SOURCE_DIR}/cpp/render/kept/include")  # the places that a key leaves to be asked
pld_test(pld_render_traced_test SOURCES tests/refusal_test.cpp DEPS pld_render_traced)
# A package's frames with it, as raw RGBA. Run by hand (tests/frames_main.cpp).
add_executable(pld-traced-frames tests/frames_main.cpp)
target_link_libraries(pld-traced-frames PRIVATE pld_render_traced pld_package_source pld_loop_engine pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks pld_view3d_raster_outputs pld_view3d)
set_target_properties(pld-traced-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# A small film's frames through the frame loop, however their sums are made.
pld_test(pld_render_traced_frames_gpu_test SOURCES tests/frames_gpu_test.cpp DEPS pld_render_traced pld_package_source pld_loop_engine pld_loop_outputs
  pld_loop_fused_outputs pld_loop_sinks pld_view3d_raster_outputs pld_view3d pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_traced_frames_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
# And the light that comes to places, beside light that can be told by hand.
pld_test(pld_render_arrived_gpu_test SOURCES tests/arrived_gpu_test.cpp DEPS pld_render_traced pld_render_sky pld_sky_check_shaders pld_view3d_raster_outputs pld_loop_outputs pld_loop_output_reference
  pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_testkit pld_gpu_trace LABELS gpu)
target_include_directories(pld_render_arrived_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
# The same of a package's frames, with each pass's time. Run by hand (tests/arrived_main.cpp).
add_executable(pld-arrived tests/arrived_main.cpp)
target_link_libraries(pld-arrived PRIVATE pld_render_traced pld_package_source pld_render_sky pld_sky_check_shaders pld_view3d_raster_outputs pld_loop_outputs pld_loop_output_reference
  pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_testkit pld_gpu_trace GTest::gtest)
target_include_directories(pld-arrived PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
set_target_properties(pld-arrived PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_render_traced_frames_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
# Not once more on the trace device (pld_pushes_test): its sums go on until what the kernels say of the picture is good enough, and no
# kernel says it there, so the suite never comes to its end.
