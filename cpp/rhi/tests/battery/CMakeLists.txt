# The RHI conformance battery (gate K2.a): run by the rhi-battery job
# (ci/jobs.d/k2.toml) through run_battery.sh, one process per backend, each
# under its validation. Not a ctest: it needs a GPU and its validation
# environment, and writes the frames the cross-backend comparison reads.
pld_shader_library(pld_rhi_battery_shaders NAMESPACE palladion::rhi::battery
  SOURCES smoke.slang basics.slang portability.slang coverage.slang hazard.slang syncstats.slang inflight.slang resources.slang bias.slang)

add_executable(pld_rhi_battery
  battery_main.cpp smoke_test.cpp basics_test.cpp portability_test.cpp negative_test.cpp hazard_test.cpp inflight_test.cpp
  resources_test.cpp cache_test.cpp)
target_compile_options(pld_rhi_battery PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld_rhi_battery PRIVATE pld_rhi_battery_shaders pld_rhi GTest::gtest)
