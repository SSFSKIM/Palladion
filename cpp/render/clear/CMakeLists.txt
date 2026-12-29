# cpp/render/clear/ — owner C12: what is seen in clear solids, by rays through them.
pld_library(pld_render_clear SOURCES src/clear.cpp src/thrown.cpp src/hidden.cpp src/frame.cpp src/solids.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_ir pld_render_rays DEPS pld_view3d pld_render_met pld_clear_shaders pld_light pld_render_context pld_exprnodes pld_rows)
# A package's frames by any quality or by the exact picture, and what each pass of them costs: the sky's two tools with more to ask for
# (tests/also.cpp). Run by hand.
set(_clear_tools pld_render_clear pld_render_sky pld_render_shadows pld_sky_check_shaders pld_clear_check_shaders pld_package_source pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_view3d_raster_outputs pld_view3d)
add_executable(pld-clear-frames ../sky/tests/frames_main.cpp tests/also.cpp)
target_link_libraries(pld-clear-frames PRIVATE ${_clear_tools})
add_executable(pld-clear-times ../sky/tests/times_main.cpp tests/also.cpp)
target_include_directories(pld-clear-times PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-clear-times PRIVATE ${_clear_tools} pld_loop_output_reference pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_trace pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-clear-frames pld-clear-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What is known of clear things, a few rays beside many ways, and the same bytes whoever draws.
pld_test(pld_render_clear_gpu_test SOURCES tests/clear_gpu_test.cpp tests/also.cpp DEPS ${_clear_tools} pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_clear_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
set_tests_properties(pld_render_clear_gpu_test PROPERTIES TIMEOUT 600)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_render_clear_gpu_test PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
