# cpp/render/shadows/ — owner C5 (3D light): how much of each lamp arrives at what a view shows.
pld_library(pld_render_shadows SOURCES src/frame.cpp src/node.cpp src/placed.cpp src/sheets.cpp src/many.cpp src/clouds.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_view3d pld_render_rays DEPS pld_shadows_shaders pld_view3d_shaders pld_render_context pld_render_map pld_light)
# A package's own frames: their shares beside many rays', and what each pass costs. Run by hand (tests/shares_main.cpp).
add_executable(pld-lamp-shares tests/shares_main.cpp)
target_include_directories(pld-lamp-shares PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
target_link_libraries(pld-lamp-shares PRIVATE pld_render_shadows pld_shadows_check_shaders pld_render_rays pld_view3d pld_exprnodes pld_motion_composite
  pld_package_source pld_gpu_trace pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-lamp-shares PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(_checks pld_render_shadows pld_shadows_check_shaders pld_render_rays pld_view3d pld_exprnodes pld_motion_composite pld_gpu_trace pld_gpu_testkit)
pld_test(pld_render_shadows_test SOURCES tests/shadows_test.cpp DEPS ${_checks})
pld_test(pld_render_shadows_gpu_test SOURCES tests/shadows_gpu_test.cpp DEPS ${_checks} pld_cuts LABELS gpu)
pld_test(pld_render_shadows_clouds_gpu_test SOURCES tests/clouds_gpu_test.cpp DEPS ${_checks} LABELS gpu)
foreach(test pld_render_shadows_test pld_render_shadows_gpu_test pld_render_shadows_clouds_gpu_test)
  target_include_directories(${test} PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
endforeach()
set_tests_properties(pld_render_shadows_gpu_test PROPERTIES TIMEOUT 1800)
# A small film's frames through the frame loop, whoever draws them.
pld_test(pld_render_shadows_frames_gpu_test SOURCES tests/frames_gpu_test.cpp DEPS pld_render_sky pld_render_shadows pld_sky_check_shaders pld_package_source pld_loop_engine
  pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks pld_view3d_raster_outputs pld_view3d pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_shadows_frames_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
set_tests_properties(pld_render_shadows_frames_gpu_test PROPERTIES TIMEOUT 5400)  # its many pipelines, as in view3d/CMakeLists.txt
# Cards that stand in light, beside meshes in their place.
pld_test(pld_render_sheets_gpu_test SOURCES tests/sheets_gpu_test.cpp DEPS pld_render_sky pld_render_shadows pld_sky_check_shaders pld_package_source pld_loop_engine
  pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks pld_view3d_raster_outputs pld_view3d pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_sheets_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
set_tests_properties(pld_render_sheets_gpu_test PROPERTIES TIMEOUT 1800)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_render_shadows_gpu_test pld_render_shadows_frames_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
  # Beside the shader checks Metal's API allows a kernel half its group memory, and the clouds' take more.
  set_tests_properties(pld_render_shadows_clouds_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
endif()
# Once more with no GPU, for what the layer refuses to push.
pld_pushes_test(pld_render_shadows)
pld_pushes_test(pld_render_shadows_frames)
