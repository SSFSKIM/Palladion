pld_library(pld_coverage2d_cpu SOURCES src/cpu.cpp src/cpu_flat.cpp src/cpu_lanes.cpp
  PUBLIC_DEPS pld_coverage2d pld_scene)
pld_test(pld_coverage2d_cpu_test SOURCES tests/cpu_test.cpp DEPS pld_coverage2d_cpu pld_render_tier0_overlay)
add_executable(pld-n5-cpu-check tests/cpu_check.cpp)
target_link_libraries(pld-n5-cpu-check PRIVATE pld_coverage2d_cpu pld_perf_pdl)
set_target_properties(pld-n5-cpu-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
include(tests/cpu_bench.cmake)
# CPU measurement only: no renderer or device.
add_executable(pld-n5-change-lags tests/change_lags.cpp)
target_link_libraries(pld-n5-change-lags PRIVATE pld_coverage2d_cpu)
set_target_properties(pld-n5-change-lags PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
