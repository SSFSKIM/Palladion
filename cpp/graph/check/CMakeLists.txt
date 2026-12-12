# cpp/graph/check/ — graph-check (C12 N3, M3 part 1): N3's test kinds with real kernels (shaders/graph), the harness
# that plans, instantiates and runs their graphs on a device, and the arms. In no production library (the plan's D19).
# The arms run twice: on the trace device as a CPU test (structure), and on each GPU executor in graph-check (bytes),
# which ci/jobs.d/n3.toml runs through cpp/gpu/testkit/run_battery.sh.
add_library(pld_graph_check OBJECT kinds.cpp harness.cpp arms.cpp exact.cpp evidence.cpp salt.cpp ../tests/test_kinds.cpp)
target_link_libraries(pld_graph_check PUBLIC pld_graph pld_graph_shaders pld_graph_control_shaders pld_graph_hw_shaders
  pld_graph_probe_shaders pld_graph_probe_free_shaders pld_graph_cost_salt_shaders GTest::gtest)
target_compile_options(pld_graph_check PRIVATE -Wall -Wextra -ffp-contract=off ${_pld_graph_prefix_map})

# The arms on the trace device of each class: no GPU, no `gpu` label (unit and unit-sanitize).
pld_graph_test(pld_graph_check_test SOURCES check_test.cpp DEPS pld_graph_check pld_gpu_trace)

# The pin's evidence at build time: the compiled modules read on the CPU (SPIR-V everywhere, Metal's intermediate code
# where the host has Apple's compiler).
pld_graph_test(pld_graph_pin_test SOURCES pin_test.cpp DEPS pld_graph_check)

# graph-check: the arms on a GPU. Not a ctest (it needs a GPU and its validation environment).
add_executable(graph-check graph_check.cpp cost.cpp)
target_compile_options(graph-check PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})
target_link_libraries(graph-check PRIVATE pld_graph_check pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard)
set_target_properties(graph-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The job script's choice of executors and its condition on the cpu-vulkan extra, with stand-ins (no GPU).
add_test(NAME pld_graph_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/run_graph_check_test.sh")
