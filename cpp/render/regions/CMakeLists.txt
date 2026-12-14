pld_library(pld_regions SOURCES src/regions.cpp src/mesh.cpp src/submission.cpp PUBLIC_DEPS pld_scene)
pld_test(pld_regions_test SOURCES tests/regions_test.cpp tests/mesh_test.cpp tests/submission_test.cpp DEPS pld_regions)

pld_library(pld_motion_composite SOURCES src/composite.cpp PUBLIC_DEPS pld_regions pld_graph)
pld_test(pld_motion_composite_test SOURCES tests/composite_test.cpp DEPS pld_motion_composite)
target_link_libraries(pld_motion_composite PRIVATE pld_motion_shaders)
target_include_directories(pld_motion_composite PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/frame/src")

# Through gpu/testkit/run_battery.sh, not a host-default ctest.
add_executable(pld-motion-check tests/cluster_gpu_test.cpp tests/composite_gpu_test.cpp)
target_compile_options(pld-motion-check PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-motion-check PRIVATE pld_motion_composite pld_regions_check_shaders
  pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-motion-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME pld_motion_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_test.sh")

# Local work-count trial, no GPU.
add_executable(pld-finished-tiles EXCLUDE_FROM_ALL tests/finished_tiles.cpp)
target_link_libraries(pld-finished-tiles PRIVATE pld_perf_pdl)
target_compile_options(pld-finished-tiles PRIVATE -Wall -Wextra)

add_executable(pld-hold-probe EXCLUDE_FROM_ALL tests/hold.cpp)
target_link_libraries(pld-hold-probe PRIVATE pld_render_tier0_overlay pld_graph)
target_compile_options(pld-hold-probe PRIVATE -Wall -Wextra)
