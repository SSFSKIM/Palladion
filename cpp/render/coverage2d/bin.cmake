pld_library(pld_coverage2d_bin SOURCES src/bin.cpp src/seen.cpp src/paths.cpp PUBLIC_DEPS pld_coverage2d_cpu)
pld_test(pld_coverage2d_bin_test SOURCES tests/bin_test.cpp DEPS pld_coverage2d_bin)
add_executable(pld_coverage2d_bin_gpu_test tests/bin_gpu_test.cpp)
target_link_libraries(pld_coverage2d_bin_gpu_test PRIVATE pld_coverage2d_bin pld_coverage2d_bin_shaders
  pld_gpu_testkit pld_gpu_test_guard pld_perf_pdl GTest::gtest_main)
set_target_properties(pld_coverage2d_bin_gpu_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# A trial, until its kernels are the renderer's: drawings that change shape while the shutter is open (moving.h).
add_executable(pld-n5-moving-times tests/moving_times.cpp)
target_link_libraries(pld-n5-moving-times PRIVATE pld_coverage2d pld_coverage2d_moving_trial_shaders pld_gpu_testkit GTest::gtest)
set_target_properties(pld-n5-moving-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
