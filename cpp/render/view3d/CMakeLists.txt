# CPU preparation, device residency and recording are separate ownership boundaries.
# Local trial until the loop owns this interface.
add_library(pld_loop_residency INTERFACE)
target_include_directories(pld_loop_residency INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/standin/include")
target_link_libraries(pld_loop_residency INTERFACE pld_gpu pld_graph pld_ir)

pld_library(pld_view3d_mesh SOURCES src/mesh.cpp PUBLIC_DEPS pld_loop_residency pld_regions DEPS pld_eval)
pld_test(pld_view3d_mesh_test SOURCES tests/mesh_test.cpp DEPS pld_view3d_mesh pld_gpu_trace)

pld_library(pld_view3d_prepare SOURCES src/prepare.cpp src/card.cpp ../tier1/src/slug.cpp PUBLIC_DEPS pld_scene)
target_include_directories(pld_view3d_prepare PRIVATE ../tier1/src)
pld_test(pld_view3d_prepare_test SOURCES tests/prepare_test.cpp DEPS pld_view3d_prepare pld_perf_w3d)

pld_library(pld_view3d SOURCES src/view.cpp PUBLIC_DEPS pld_motion_composite pld_view3d_prepare pld_view3d_mesh
  DEPS pld_view3d_shaders)
pld_library(pld_relight_probe SOURCES tests/relight.cpp PUBLIC_DEPS pld_view3d DEPS pld_view3d_shaders)
pld_test(pld_view3d_record_test SOURCES tests/record_test.cpp DEPS pld_relight_probe pld_view3d pld_perf_w3d pld_gpu_trace)

# Only test executables link the RHI. Even CPU preparation by
# Tier1Pass needs a validated native device. Run explicitly, not in CPU ctest.
add_executable(pld-view3d-compare tests/compare.cpp)
target_include_directories(pld-view3d-compare PRIVATE ../tier1/src)
target_link_libraries(pld-view3d-compare PRIVATE pld_view3d_prepare pld_perf_w3d pld_render_tier1
  GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-view3d-compare PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Explicit wiring control, no production target links either the fixture or the legacy renderer.
add_executable(pld-view3d-pixels tests/pixels.cpp tests/pressure.cpp)
target_link_libraries(pld-view3d-pixels PRIVATE pld_relight_probe pld_view3d pld_overlay2d pld_view3d_control_shaders pld_motion_reference pld_gpu_testkit pld_graph_dispatch_timing
  pld_gpu_trace pld_perf_w3d pld_render_frame_testing GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-view3d-pixels PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME pld_view3d_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_test.sh")
add_test(NAME pld_view3d_trace_test COMMAND pld-view3d-pixels
  "--gtest_filter=ViewControlTrace.*" --gtest_fail_if_no_test_selected)

pld_test(pld_view3d_tail_test SOURCES tests/tail_test.cpp)
target_include_directories(pld_view3d_tail_test PRIVATE "${CMAKE_SOURCE_DIR}/shaders/view3d")

# CPU-only package probe. No native GPU or timing.
add_executable(pld-cube-shell tests/shell_probe.cpp)
target_link_libraries(pld-cube-shell PRIVATE pld_view3d pld_gpu_trace)
