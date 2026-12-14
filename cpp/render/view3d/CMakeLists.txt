# CPU preparation, device residency and recording are separate ownership boundaries.
pld_library(pld_view3d_mesh SOURCES src/mesh.cpp PUBLIC_DEPS pld_gpu pld_ir DEPS pld_eval)
pld_test(pld_view3d_mesh_test SOURCES tests/mesh_test.cpp DEPS pld_view3d_mesh pld_gpu_trace)

pld_library(pld_view3d_prepare SOURCES src/prepare.cpp src/card.cpp ../tier1/src/slug.cpp PUBLIC_DEPS pld_scene)
target_include_directories(pld_view3d_prepare PRIVATE ../tier1/src)
pld_test(pld_view3d_prepare_test SOURCES tests/prepare_test.cpp DEPS pld_view3d_prepare pld_perf_w3d)

# Only the comparison executable links the RHI. Even CPU preparation by
# Tier1Pass needs a validated native device. Run explicitly, not in CPU ctest.
add_executable(pld-view3d-compare tests/compare.cpp)
target_include_directories(pld-view3d-compare PRIVATE ../tier1/src)
target_link_libraries(pld-view3d-compare PRIVATE pld_view3d_prepare pld_perf_w3d pld_render_tier1
  GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-view3d-compare PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Opt-in CPU experiment. Slang's host prelude needs <stdfloat> in C++23;
# use its C++20 path on libc++ instead. No device or GPU targets involved.
set(relight_header "${CMAKE_CURRENT_BINARY_DIR}/relight_cpu.h")
add_custom_command(OUTPUT "${relight_header}"
  COMMAND "${PLD_SLANGC}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/relight.slang"
    -I "${CMAKE_SOURCE_DIR}/shaders/tier1" -I "${CMAKE_SOURCE_DIR}/shaders/common"
    -target cpp -entry relight -entry composite -entry directional -entry ambientDraw -o "${relight_header}" -depfile "${relight_header}.d"
  DEPENDS tests/relight.slang DEPFILE "${relight_header}.d" VERBATIM)
add_executable(pld-view3d-relight EXCLUDE_FROM_ALL tests/relight.cpp "${relight_header}")
set_target_properties(pld-view3d-relight PROPERTIES CXX_STANDARD 20)
target_include_directories(pld-view3d-relight SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(pld-view3d-relight PRIVATE -Wall -Wextra -ffp-contract=off)
target_link_libraries(pld-view3d-relight PRIVATE pld_view3d_prepare pld_perf_w3d GTest::gtest_main)
