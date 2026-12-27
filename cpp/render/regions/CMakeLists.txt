# Producer callbacks can read a frame without linking its factory or GPU code.
add_library(pld_render_context INTERFACE)
target_include_directories(pld_render_context INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_render_context INTERFACE pld_scene)
pld_test(pld_motion_worker_test SOURCES tests/worker_test.cpp DEPS pld_render_context pld_render_tier0 pld_view3d_prepare)

pld_library(pld_regions SOURCES src/regions.cpp src/mesh.cpp src/submission.cpp PUBLIC_DEPS pld_scene)
pld_test(pld_regions_test SOURCES tests/regions_test.cpp tests/mesh_test.cpp tests/submission_test.cpp DEPS pld_regions)

pld_library(pld_motion_composite SOURCES src/composite.cpp PUBLIC_DEPS pld_regions pld_graph pld_render_context)
pld_test(pld_motion_composite_test SOURCES tests/composite_test.cpp tests/context_test.cpp tests/counters_test.cpp DEPS pld_motion_composite)
target_link_libraries(pld_motion_composite PRIVATE pld_motion_shaders pld_motion_views_shaders)
target_include_directories(pld_motion_composite PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/frame/src")

pld_test(pld_looks_gpu_test SOURCES tests/looks_gpu_test.cpp DEPS pld_motion_composite pld_motion_shaders pld_looks_check_shaders pld_closedform pld_gpu_testkit LABELS gpu)
target_include_directories(pld_looks_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/frame/src")
if(APPLE)  # it opens its device with validation, and Metal reads its switches when the process starts
  set_tests_properties(pld_looks_gpu_test PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
endif()

# Through gpu/testkit/run_battery.sh, not a host-default ctest.
add_executable(pld-motion-check tests/cluster_gpu_test.cpp tests/composite_gpu_test.cpp)
target_compile_options(pld-motion-check PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-motion-check PRIVATE pld_motion_composite pld_regions_check_shaders
  pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-motion-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME pld_motion_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_test.sh")
