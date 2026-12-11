# spikes/tier0n/cpu/ — C0+: production's strip builder profiled, and a faster builder computing the same
# function (spike/tier0-native; never landed). Compiled without contraction like production (root I3).
pld_library(tier0n_cpu SOURCES src/coverage.cpp src/prof_strips.cpp src/fast_strips.cpp src/pool.cpp src/flat.cpp src/reuse.cpp
            PUBLIC_DEPS pld_render_tier0 tier0n_common)
add_executable(tier0n-cpu-bench tools/bench.cpp)
target_link_libraries(tier0n-cpu-bench PRIVATE tier0n_cpu pld_perf_pdl)
set_target_properties(tier0n-cpu-bench PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# The same builder with cycle counters in the rows phase (profiling only).
pld_library(tier0n_cpu_prof SOURCES src/coverage.cpp src/prof_strips.cpp src/fast_strips.cpp src/pool.cpp src/flat.cpp src/reuse.cpp
            PUBLIC_DEPS pld_render_tier0 tier0n_common)
target_compile_definitions(tier0n_cpu_prof PRIVATE TIER0N_FAST_PROF=1)
add_executable(tier0n-cpu-bench-prof tools/bench.cpp)
target_link_libraries(tier0n-cpu-bench-prof PRIVATE tier0n_cpu_prof pld_perf_pdl)
set_target_properties(tier0n-cpu-bench-prof PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(tier0n-cpu-frames tools/frames.cpp)
target_link_libraries(tier0n-cpu-frames PRIVATE tier0n_cpu pld_perf_pdl)
set_target_properties(tier0n-cpu-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Upload variants on Vulkan (raw Vulkan around production's resolve SPIR-V; run on the L4).
if(NOT APPLE)
  find_package(Vulkan REQUIRED)
  add_executable(tier0n-cpu-upload tools/upload_vk.cpp)
  target_link_libraries(tier0n-cpu-upload PRIVATE tier0n_cpu pld_perf_pdl pld_render_tier0_gpu pld_tier0_shaders Vulkan::Vulkan)
  set_target_properties(tier0n-cpu-upload PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
