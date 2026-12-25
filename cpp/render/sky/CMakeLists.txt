# cpp/render/sky/ — owner C5 (3D light): how much of the light from all round arrives at what a view shows.
pld_library(pld_render_sky SOURCES src/frame.cpp src/node.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_view3d pld_render_rays DEPS pld_sky_shaders pld_render_context pld_render_shadows pld_exprnodes)
# A package's frames with it, or with the exact light beside: run by hand (tests/frames_main.cpp).
add_executable(pld-sky-frames tests/frames_main.cpp)
set(_frames pld_render_sky pld_sky_check_shaders pld_package_source pld_loop_engine pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks
  pld_view3d_raster_outputs pld_view3d)
target_link_libraries(pld-sky-frames PRIVATE ${_frames})
set_target_properties(pld-sky-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What arrives against closed forms, and that it is the same whatever came before.
pld_test(pld_render_sky_gpu_test SOURCES tests/sky_gpu_test.cpp DEPS pld_render_sky pld_sky_check_shaders pld_view3d_raster_outputs pld_loop_outputs pld_loop_output_reference
  pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_testkit pld_gpu_trace LABELS gpu)
target_include_directories(pld_render_sky_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
set_tests_properties(pld_render_sky_gpu_test PROPERTIES TIMEOUT 600)
# A small film's frames, whoever draws them.
pld_test(pld_render_sky_frames_gpu_test SOURCES tests/frames_gpu_test.cpp DEPS ${_frames} pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_sky_frames_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
set_tests_properties(pld_render_sky_frames_gpu_test PROPERTIES TIMEOUT 600)
# Copies that move by formulas: whoever draws them, and beside a node for each.
pld_test(pld_render_copies_frames_gpu_test SOURCES tests/copies_frames_gpu_test.cpp DEPS ${_frames} pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_render_copies_frames_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
set_tests_properties(pld_render_copies_frames_gpu_test PROPERTIES TIMEOUT 600)
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_render_sky_gpu_test pld_render_sky_frames_gpu_test pld_render_copies_frames_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
# What each pass of a package's frames costs. Run by hand (tests/times_main.cpp).
add_executable(pld-sky-times tests/times_main.cpp)
target_include_directories(pld-sky-times PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-sky-times PRIVATE ${_frames} pld_render_shadows pld_loop_output_reference pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_trace
  pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-sky-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# A whole film's passes, drawn as a master is. Run by hand (tests/film_main.cpp).
add_executable(pld-lit-film tests/film_main.cpp)
target_include_directories(pld-lit-film PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-lit-film PRIVATE ${_frames} pld_render_shadows pld_loop_output_reference pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_trace
  pld_gpu_testkit GTest::gtest pld_gpu_test_guard ${CMAKE_DL_LIBS})
set_target_properties(pld-lit-film PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# The light at the same points of a film's things some frames later. Run by hand (tests/over_time_main.cpp).
add_executable(pld-light-over-time tests/over_time_main.cpp)
target_include_directories(pld-light-over-time PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-light-over-time PRIVATE ${_frames} pld_render_shadows pld_light pld_loop_output_reference pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_trace
  pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-light-over-time PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# A film whose colours are read from pictures at stated frames, a trial. Run by hand (tests/kept_main.cpp).
add_executable(pld-lit-kept tests/kept_main.cpp)
target_include_directories(pld-lit-kept PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
target_link_libraries(pld-lit-kept PRIVATE ${_frames} pld_render_shadows pld_light pld_loop_output_reference pld_loop_check_shaders pld_motion_composite pld_exprnodes pld_gpu_trace
  pld_gpu_testkit GTest::gtest pld_gpu_test_guard ${CMAKE_DL_LIBS})
set_target_properties(pld-lit-kept PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What a package's frames build for their light, counted without a device. Run by hand (tests/count_main.cpp).
add_executable(pld-lit-count tests/count_main.cpp)
target_link_libraries(pld-lit-count PRIVATE pld_render_sky pld_render_shadows pld_package_source pld_exprnodes_layout)
set_target_properties(pld-lit-count PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
