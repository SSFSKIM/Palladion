# perf/tools/pdl/ — owner K5 (C1 FD2): Tier 0's reader of PDL v1 (the Wave-0 display lists and
# S1's fixtures), `pld-tier0` over it, and the judgement of Tier 0 against K4's exact-area
# reference through the harness's commands (it links nothing from tests/reference/).
find_package(blake3 CONFIG REQUIRED)

pld_library(pld_perf_pdl SOURCES src/pdl.cpp PUBLIC_DEPS pld_render_tier0)
pld_test(pld_perf_pdl_test SOURCES tests/pdl_test.cpp DEPS pld_perf_pdl)

add_executable(pld-tier0 tools/pld_tier0.cpp)
target_compile_options(pld-tier0 PRIVATE -Wall -Wextra)
target_link_libraries(pld-tier0 PRIVATE pld_perf_pdl BLAKE3::blake3)
set_target_properties(pld-tier0 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The four fixtures through Tier 0, one frame at 1080p in each mode: the end-to-end path under
# every build, the sanitizers' included. The full judgement (four frames, 1080p and 4K) is the
# gate's `reference` entry in ci/jobs.d/k5.toml.
find_program(PLD_PYTHON3 python3 REQUIRED)
add_test(NAME pld_tier0_fixtures
  COMMAND "${PLD_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/judge_fixtures.py" --bin "${CMAKE_BINARY_DIR}/bin"
          --frames 2 --scales 1)
set_tests_properties(pld_tier0_fixtures PROPERTIES LABELS reference)

# The judge's failure path: a failing tool is named, and no absolute path reaches the log.
add_test(NAME pld_tier0_judge_selftest
  COMMAND "${PLD_PYTHON3}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_judge.py"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# Tier 0's GPU resolve over PDL lists: the check against the CPU mirror on the fixtures (the gate's
# tier0-gpu) and the timed replay of W-math (tier0-replay), ci/jobs.d/k5.toml.
find_package(ZLIB REQUIRED)
add_executable(pld-tier0-gpu tools/pld_tier0_gpu.cpp)
target_compile_options(pld-tier0-gpu PRIVATE -Wall -Wextra)
target_link_libraries(pld-tier0-gpu PRIVATE pld_perf_pdl pld_render_tier0_gpu BLAKE3::blake3 ZLIB::ZLIB)
set_target_properties(pld-tier0-gpu PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME pld_tier0_gpu_inputs
  COMMAND "${PLD_PYTHON3}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_tier0_gpu_inputs.py"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(pld_tier0_gpu_inputs PROPERTIES ENVIRONMENT "PLD_TIER0_GPU=$<TARGET_FILE:pld-tier0-gpu>")

# K5.e probe (evidence, never pushed)
add_executable(k5e-probe k5e/k5e_probe.cpp)
target_link_libraries(k5e-probe PRIVATE pld_perf_pdl)
set_target_properties(k5e-probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(k5e-pipe k5e/k5e_pipe.cpp)
target_link_libraries(k5e-pipe PRIVATE pld_perf_pdl pld_render_tier0_gpu)
set_target_properties(k5e-pipe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
