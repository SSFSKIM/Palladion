# The RHI conformance battery (gate K2.a): run by the rhi-battery job
# (ci/jobs.d/k2.toml) through run_battery.sh, one process per backend, each
# under its validation. Not a ctest: it needs a GPU and its validation
# environment, and writes the frames the cross-backend comparison reads.
pld_shader_library(pld_rhi_battery_shaders NAMESPACE palladion::rhi::battery
  SOURCES smoke.slang basics.slang portability.slang coverage.slang hazard.slang syncstats.slang inflight.slang resources.slang bias.slang variants.slang
  handoff.slang differential.slang differential_table.slang exemption.slang timing.slang timing_render.slang)

add_executable(pld_rhi_battery
  battery_main.cpp smoke_test.cpp basics_test.cpp portability_test.cpp negative_test.cpp hazard_test.cpp inflight_test.cpp
  resources_test.cpp cache_test.cpp variants_test.cpp variants_vk.cpp
  handoff_test.cpp differential_test.cpp timing_test.cpp failure_test.cpp staging_test.cpp refused_test.cpp mutant_program.cpp ../sync_model.cpp)
# Vulkan structures are initialised as {sType} with the rest zeroed.
set_source_files_properties(variants_vk.cpp handoff_test.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
if(APPLE)
  target_sources(pld_rhi_battery PRIVATE variants_mtl.mm gate_mtl.mm pass_start_mtl.mm metal_hooks_mtl.mm)
  set_source_files_properties(variants_mtl.mm gate_mtl.mm pass_start_mtl.mm metal_hooks_mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(pld_rhi_battery PRIVATE "-framework CoreVideo" "-framework IOSurface" "-framework CoreFoundation")
endif()
target_compile_options(pld_rhi_battery PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld_rhi_battery PRIVATE pld_rhi_battery_shaders pld_rhi_preset GTest::gtest pld_gpu_test_guard)
