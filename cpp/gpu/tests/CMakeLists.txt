# The layer's CPU tests: no device, no `gpu` label (they run in `unit` and `unit-sanitize`).
set(_t "${CMAKE_CURRENT_SOURCE_DIR}")

pld_test(pld_gpu_pass_graph_test SOURCES pass_graph_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_pass_graph_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_derive_test SOURCES derive_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_derive_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_core_test SOURCES core_test.cpp brackets_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_core_test PRIVATE ${_pld_gpu_prefix_map})

# The symbolic checker: a model of what each API's dependencies mean (sync_model.*, ported from cpp/rhi's, not linked),
# judging what each lowering records over seeded random scenarios.
pld_test(pld_gpu_symcheck_test SOURCES symcheck_test.cpp sync_model.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_symcheck_test PRIVATE ${_pld_gpu_prefix_map})

# The core battery (the plan's M2): run by the gpu-battery job (ci/jobs.d/n2.toml) through
# cpp/gpu/testkit/run_battery.sh, one process per executor, each under its validation. Not a ctest: it needs a GPU and
# its validation environment, and the MacBook runs no GPU program.
set(_classic_spv "${CMAKE_CURRENT_BINARY_DIR}/battery/classic.spv")
set(_classic_h "${CMAKE_CURRENT_BINARY_DIR}/battery/include/classic_spirv.h")
add_custom_command(OUTPUT "${_classic_h}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/battery/include"
  COMMAND "${PLD_SLANGC}" "${_t}/battery/classic.slang" -target spirv -entry main -stage compute -o "${_classic_spv}"
  COMMAND "${CMAKE_COMMAND}" -DIN=${_classic_spv} -DOUT=${_classic_h} -P "${_t}/battery/embed.cmake"
  DEPENDS "${_t}/battery/classic.slang" "${_t}/battery/embed.cmake"
  COMMENT "slangc classic.slang (the validation control's classic descriptor kernel)"
  VERBATIM)
add_executable(pld_gpu_battery
  battery/basics_test.cpp battery/differential.cpp battery/differential_test.cpp battery/mutations_test.cpp battery/assumptions_test.cpp
  battery/hang_rule_test.cpp battery/validation_test.cpp battery/submission_test.cpp battery/hang_test.cpp
  battery/vk_copy_order_test.cpp battery/copy_order_343_test.cpp "${_classic_h}")
target_include_directories(pld_gpu_battery PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/battery/include")
# Vulkan structures are initialised as {sType} with the rest zeroed.
set_source_files_properties(battery/validation_test.cpp battery/vk_copy_order_test.cpp
  PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
target_compile_options(pld_gpu_battery PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld_gpu_battery PRIVATE pld_gpu_testkit pld_gpu_battery_shaders Vulkan::Vulkan GTest::gtest_main
  pld_gpu_test_guard)

# run_battery.sh's executor selection, with a stand-in binary (no GPU).
add_test(NAME pld_gpu_run_battery_test COMMAND bash "${_t}/../testkit/run_battery_test.sh")

# The battery's graphs on the CPU: every graph the differential generator makes is valid and records whole on the
# trace device of each class (no GPU; a ctest in unit and unit-sanitize).
pld_test(pld_gpu_battery_graphs_test SOURCES battery/graphs_test.cpp battery/differential.cpp
  DEPS pld_gpu_trace pld_gpu_testkit pld_gpu_battery_shaders)
target_compile_options(pld_gpu_battery_graphs_test PRIVATE ${_pld_gpu_prefix_map})
