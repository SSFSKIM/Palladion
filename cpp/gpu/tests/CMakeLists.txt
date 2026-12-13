# The layer's CPU tests: no device, no `gpu` label (they run in `unit` and `unit-sanitize`).
set(_t "${CMAKE_CURRENT_SOURCE_DIR}")

pld_test(pld_gpu_pass_graph_test SOURCES pass_graph_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_pass_graph_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_derive_test SOURCES derive_test.cpp DEPS pld_gpu)
target_compile_options(pld_gpu_derive_test PRIVATE ${_pld_gpu_prefix_map})

pld_test(pld_gpu_core_test SOURCES core_test.cpp brackets_test.cpp pools_test.cpp DEPS pld_gpu_trace)
target_compile_options(pld_gpu_core_test PRIVATE ${_pld_gpu_prefix_map})

# The symbolic checker: a model of what each API's dependencies mean (sync_model.*, ported from cpp/rhi's, not linked),
# judging what each lowering records over seeded random scenarios.
# It also judges the battery's mutation arm's generated graphs (battery/differential.cpp), hence the battery's library.
pld_test(pld_gpu_symcheck_test SOURCES symcheck_test.cpp sync_model.cpp battery/differential.cpp
  DEPS pld_gpu_testkit pld_gpu_battery_shaders)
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
# M3's cases: ownership across graphs, budget, refusal and faults.
set(_pld_gpu_battery_m3 battery/products_test.cpp battery/frames_test.cpp battery/budget_test.cpp battery/recording_test.cpp battery/steady_test.cpp battery/rate_test.cpp
  battery/refusal_test.cpp battery/errors_test.cpp battery/encoder_cost_test.cpp)
add_executable(pld_gpu_battery
  battery/basics_test.cpp battery/differential.cpp battery/differential_test.cpp battery/mutations_test.cpp battery/assumptions_test.cpp
  battery/hang_rule_test.cpp battery/validation_test.cpp battery/submission_test.cpp battery/hang_test.cpp battery/sched_test.cpp
  ${_pld_gpu_battery_m3} "${_classic_h}")
target_include_directories(pld_gpu_battery PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/battery/include")
# Vulkan structures are initialised as {sType} with the rest zeroed.
set_source_files_properties(battery/validation_test.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
target_compile_options(pld_gpu_battery PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld_gpu_battery PRIVATE pld_gpu_testkit pld_gpu_battery_shaders Vulkan::Vulkan GTest::gtest_main
  pld_gpu_test_guard)

# run_battery.sh's executor selection, with a stand-in binary (no GPU).
add_test(NAME pld_gpu_run_battery_test COMMAND bash "${_t}/../testkit/run_battery_test.sh")

# The battery's graphs on the CPU: every graph the differential generator makes is valid and records whole on the
# trace device of each class (no GPU; a ctest in unit and unit-sanitize).
pld_test(pld_gpu_battery_graphs_test SOURCES battery/graphs_test.cpp battery/differential.cpp
  DEPS pld_gpu_testkit pld_gpu_battery_shaders)
target_compile_options(pld_gpu_battery_graphs_test PRIVATE ${_pld_gpu_prefix_map})

# The battery's flows on the CPU (no GPU; ctests in unit and unit-sanitize): M3's cases and the differential
# generator's run on a trace device of each class whose submissions complete on their own (testkit's executors
# trace-apple and trace-vulkan), so their recordings, submissions, refusals, outcomes, hooks and memory are exercised
# before a GPU's time is spent; nothing a kernel would compute is checked there. flow_main.cpp forces a trace executor:
# this binary never opens a GPU.
add_executable(pld_gpu_battery_flow battery/flow_main.cpp battery/differential.cpp battery/differential_test.cpp
  ${_pld_gpu_battery_m3})
target_compile_options(pld_gpu_battery_flow PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld_gpu_battery_flow PRIVATE pld_gpu_testkit pld_gpu_battery_shaders GTest::gtest)
foreach(_cls apple vulkan)
  add_test(NAME pld_gpu_battery_flow_${_cls} COMMAND pld_gpu_battery_flow)
  set_tests_properties(pld_gpu_battery_flow_${_cls} PROPERTIES
    ENVIRONMENT "PALLADION_GPU_EXECUTOR=trace-${_cls}")
endforeach()
