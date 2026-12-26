# cpp/render/rays/ — owner C5 (3D light): the frame's scene as one structure to ask rays of, for shadows.
pld_library(pld_render_rays SOURCES src/casters.cpp src/nodes.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_loop_residency pld_view3d_mesh DEPS pld_rays_shaders pld_exprnodes_layout pld_render_context pld_rows pld_shapes)
# Which thing a ray met, and of what material: for kernels with met.slang.
pld_library(pld_render_met SOURCES src/met.cpp PUBLIC_DEPS pld_render_rays pld_view3d pld_graph pld_scene DEPS pld_rows pld_render_context)
pld_test(pld_render_met_test SOURCES tests/met_test.cpp DEPS pld_render_met pld_rows pld_view3d pld_render_context pld_gpu_trace pld_ir_build pld_eval_testing)
target_include_directories(pld_render_met_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
pld_test(pld_render_rays_test SOURCES tests/casters_test.cpp tests/nodes_test.cpp
  DEPS pld_render_rays pld_rows pld_shapes pld_rays_check_shaders pld_exprnodes pld_coverage2d_node pld_motion_composite pld_gpu_trace)
target_include_directories(pld_render_rays_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
pld_test(pld_render_rays_gpu_test SOURCES tests/rays_gpu_test.cpp
  DEPS pld_render_rays pld_patches pld_rows pld_shapes pld_rays_check_shaders pld_exprnodes pld_coverage2d_node pld_motion_composite pld_loop_engine pld_gpu_trace pld_gpu_testkit pld_ir_build pld_eval_testing LABELS gpu)
target_include_directories(pld_render_rays_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/shapes/tests" "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
if(APPLE)  # Metal reads its validation switches when the process starts
  set_tests_properties(pld_render_rays_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()
# A package's own frames: rays against the CPU's answer, and what each part costs. Run by hand (tests/scene_main.cpp).
add_executable(pld-scene-rays tests/scene_main.cpp)
target_include_directories(pld-scene-rays PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests")
target_link_libraries(pld-scene-rays PRIVATE pld_render_rays pld_rows pld_shapes pld_rays_check_shaders pld_exprnodes pld_coverage2d_node pld_motion_composite pld_package_source
  pld_gpu_trace pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-scene-rays PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What a large mesh whose points are data over time costs. Run by hand (tests/posed_main.cpp).
add_executable(pld-posed-rays tests/posed_main.cpp)
target_include_directories(pld-posed-rays PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/tests" "${CMAKE_SOURCE_DIR}/cpp/render/shapes/tests")
target_link_libraries(pld-posed-rays PRIVATE pld_render_rays pld_rows pld_shapes pld_rays_check_shaders pld_exprnodes pld_coverage2d_node pld_motion_composite
  pld_gpu_trace pld_gpu_testkit GTest::gtest pld_gpu_test_guard)
set_target_properties(pld-posed-rays PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
