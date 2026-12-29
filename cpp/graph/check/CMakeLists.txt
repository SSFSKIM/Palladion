# cpp/graph/check/ — graph-check (C12 N3, M3 part 1): N3's test kinds with real kernels (shaders/graph), the harness
# that plans, instantiates and runs their graphs on a device, and the arms. In no production library (the plan's D19).
# The arms run twice: on the trace device as a CPU test (structure), and on each GPU executor in graph-check (bytes),
# which ci/jobs.d/n3.toml runs through cpp/gpu/testkit/run_battery.sh.
# Case (f)'s rule, one dispatch at a time (include/palladion/graph/check/dispatch_timing.h): test-only, linking pld_graph
# alone, for graph-check's arm and the advisor's n4-view3d arm. Its own test runs on the trace device's timestamps.
pld_library(pld_graph_dispatch_timing SOURCES dispatch_timing.cpp PUBLIC_DEPS pld_graph)
target_compile_options(pld_graph_dispatch_timing PRIVATE ${_pld_graph_prefix_map})
pld_graph_test(pld_graph_dispatch_timing_test SOURCES dispatch_timing_test.cpp
  DEPS pld_graph_dispatch_timing pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)

# The stamp-free calibration (include/palladion/graph/check/calibrate.h): measure_point over a caller's own graph and the
# per-term envelope fit. Test-support only, linking pld_graph and the timing rule alone (never graph-check's kinds or
# shaders), so any lane can calibrate its own Costs with it. Its test runs on the CPU and the trace device. Its linear
# program is exact (exact_lp.h over exact_int.h), with its own CPU test.
pld_library(pld_graph_calibrate SOURCES calibrate.cpp exact_lp.cpp keep_awake.cpp PUBLIC_DEPS pld_graph pld_graph_dispatch_timing)
target_link_libraries(pld_graph_calibrate PRIVATE pld_graph_awake_shaders)
target_compile_options(pld_graph_calibrate PRIVATE ${_pld_graph_prefix_map})
pld_graph_test(pld_graph_calibrate_test SOURCES calibrate_test.cpp
  DEPS pld_graph_calibrate pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
pld_graph_test(pld_graph_exact_lp_test SOURCES exact_lp_test.cpp DEPS pld_graph_calibrate)
# A sitting's record (include/palladion/graph/check/calibrate_io.h) and the filter's fits apart from its kernels
# (calibrate_filter_fit.h): the sitting and the CPU refit, graph-calibrate-refit <record>, fit through the same specs.
pld_library(pld_graph_calibrate_io SOURCES calibrate_io.cpp calibrate_filter_fit.cpp PUBLIC_DEPS pld_graph_calibrate)
target_compile_options(pld_graph_calibrate_io PRIVATE ${_pld_graph_prefix_map})
add_executable(graph-calibrate-refit calibrate_refit.cpp)
target_compile_options(graph-calibrate-refit PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})
target_link_libraries(graph-calibrate-refit PRIVATE pld_graph_calibrate_io)
set_target_properties(graph-calibrate-refit PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
pld_graph_test(pld_graph_calibrate_io_test SOURCES calibrate_io_test.cpp DEPS pld_graph_calibrate_io)
target_compile_definitions(pld_graph_calibrate_io_test PRIVATE
  PLD_GRAPH_CALIBRATE_REFIT="$<TARGET_FILE:graph-calibrate-refit>"
  PLD_GRAPH_CALIBRATE_SINGLE_V3="${CMAKE_CURRENT_SOURCE_DIR}/calibration/tape.fixup.20261217-115602.v3.seal.txt")
add_dependencies(pld_graph_calibrate_io_test graph-calibrate-refit)

# Reuse equals rendering again (include/palladion/graph/check/reuse.h): one frame through the layer a stage at a time,
# and the comparison of a fused form across a shared product read, published, kept and fused, and kept and unfused.
# Test-only, linking pld_graph alone (never graph-check's kinds or shaders), so N4 and N5 compare their own forms with it
# in their own jobs.
pld_library(pld_graph_reuse_check SOURCES reuse.cpp PUBLIC_DEPS pld_graph)
target_compile_options(pld_graph_reuse_check PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})

add_library(pld_graph_check OBJECT kinds.cpp harness.cpp arms.cpp run_arms.cpp exact.cpp evidence.cpp salt.cpp
  memory_arms.cpp recycle_arm.cpp chunk_runs.cpp stamp_gaps.cpp calibrate_filter.cpp calibrate_filter_checks.cpp
  reuse_kinds.cpp reuse_arms.cpp
  ../tests/test_kinds.cpp)
target_link_libraries(pld_graph_check PUBLIC pld_graph pld_graph_dispatch_timing pld_graph_calibrate pld_graph_calibrate_io pld_graph_shaders pld_graph_control_shaders pld_graph_hw_shaders
  pld_graph_probe_shaders pld_graph_probe_free_shaders pld_graph_cost_salt_shaders pld_graph_recycle_shaders
  pld_graph_reuse_check pld_graph_reuse_shaders
  GTest::gtest)
target_compile_options(pld_graph_check PRIVATE -Wall -Wextra -ffp-contract=off ${_pld_graph_prefix_map})

# The arms on the trace device of each class: no GPU, no `gpu` label (unit and unit-sanitize).
pld_graph_test(pld_graph_check_test SOURCES check_test.cpp DEPS pld_graph_check pld_gpu_trace)
# Part 2's arms (reuse_arms.h) on the trace device, and the comparison's own refusals; then the same flows on a trace
# device that delivers on a thread of its own, where the in-flight state rests on the gate as it does on a GPU.
pld_graph_test(pld_graph_reuse_test SOURCES reuse_test.cpp DEPS pld_graph_check pld_gpu_trace pld_gpu_testkit)
foreach(_cls apple vulkan)
  add_test(NAME pld_graph_reuse_flow_${_cls} COMMAND pld_graph_reuse_test --gtest_filter=Flow.*)
  set_tests_properties(pld_graph_reuse_flow_${_cls} PROPERTIES ENVIRONMENT "PALLADION_GPU_EXECUTOR=trace-${_cls}")
endforeach()
# graph-cost's memory arms (memory_arms.h) without a GPU: their schedules on the CPU and their graphs on the trace device.
pld_graph_test(pld_graph_memory_test SOURCES memory_test.cpp DEPS pld_graph_check pld_gpu_trace)

# graph-check's frame pool (frame_pool.h): the helper every graph-check and graph-cost device starts from, on the
# trace device (no GPU).
pld_graph_test(pld_graph_frame_pool_test SOURCES frame_pool_test.cpp DEPS pld_graph pld_gpu_testkit)
# The wait for room (frame_admit.h) on the trace device: a held frame, idle buildup, a Never, a timed sample that waited,
# a LoansEnd redo, a frame without loans, a contract violation, an outstanding wait, a starved wait, and a unit's
# stream region (graph::prepare) that waits, and that meets its frame's loan.
pld_graph_test(pld_graph_frame_admit_test SOURCES frame_admit_test.cpp DEPS pld_graph pld_graph_calibrate pld_gpu_trace)
# ... and every device open, admission, record, growth and preparation under cpp/graph/check comes through it (a source
# scan).
add_test(NAME pld_graph_check_opens_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/check_opens.sh")

# The pin's evidence at build time: the compiled modules read on the CPU (SPIR-V everywhere, Metal's intermediate code
# where the host has Apple's compiler).
pld_graph_test(pld_graph_pin_test SOURCES pin_test.cpp DEPS pld_graph_check)

# graph-check: the arms on a GPU. Not a ctest (it needs a GPU and its validation environment).
add_executable(graph-check graph_check.cpp cost.cpp memory_cost.cpp cost_runs.cpp)
target_compile_options(graph-check PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})
target_link_libraries(graph-check PRIVATE pld_graph_check pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard)
set_target_properties(graph-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# The text-to-library step alone (text_to_library.h) and the load from data (library_from_data.h): Metal's, in both
# binaries that run cost.cpp on macOS.
if(APPLE)
  set_source_files_properties(text_to_library.mm library_from_data.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_sources(graph-check PRIVATE text_to_library.mm library_from_data.mm)
  target_link_libraries(graph-check PRIVATE "-framework Metal" "-framework Foundation")
endif()

# graph-entries-cost: the host time of a batch call and of making a page, for "Kept entries" (N3's plan). By hand, in no
# job: its GPU cases need a device, its batch cases none (--gtest_filter='EntriesCostBatch.*').
add_executable(graph-entries-cost entries_cost.cpp)
target_compile_options(graph-entries-cost PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})
target_link_libraries(graph-entries-cost PRIVATE pld_graph pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard)
set_target_properties(graph-entries-cost PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# graph-cost-coldcache (macOS): graph-cost's cases linked once more, with an Info.plist section whose bundle identifier
# gives Apple's shader cache a folder of the binary's own, which run_graph_check.sh empties (a checked delete) before
# each process of the archive arm (GraphCostColdCache, compiled into this binary alone). In no job but graph-cost.
if(APPLE)
  set(_pld_cold_plist "${CMAKE_CURRENT_BINARY_DIR}/graph-cost-coldcache.plist")
  file(WRITE "${_pld_cold_plist}" [=[<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key>
  <string>org.palladion.graph-cost-cold</string>
  <key>CFBundleName</key>
  <string>graph-cost-coldcache</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
</dict>
</plist>
]=])
  add_executable(graph-cost-coldcache cost.cpp text_to_library.mm library_from_data.mm)
  target_compile_definitions(graph-cost-coldcache PRIVATE PLD_GRAPH_COST_COLD=1)
  target_compile_options(graph-cost-coldcache PRIVATE -Wall -Wextra ${_pld_graph_prefix_map})
  target_link_libraries(graph-cost-coldcache PRIVATE pld_graph_check pld_gpu_testkit GTest::gtest_main pld_gpu_test_guard
    "-framework CoreFoundation" "-framework Metal" "-framework Foundation")
  target_link_options(graph-cost-coldcache PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${_pld_cold_plist}")
  set_target_properties(graph-cost-coldcache PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LINK_DEPENDS "${_pld_cold_plist}")
  # Signed again (ad hoc) under the same identifier, so the signature binds the embedded Info.plist and names the
  # identifier too: the linker's own ad hoc signature takes the file name and binds no plist.
  add_custom_command(TARGET graph-cost-coldcache POST_BUILD
    COMMAND codesign --force --sign - --identifier org.palladion.graph-cost-cold "$<TARGET_FILE:graph-cost-coldcache>"
    VERBATIM)
endif()

# The job script's choice of executors and its condition on the cpu-vulkan extra, with stand-ins (no GPU).
add_test(NAME pld_graph_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/run_graph_check_test.sh")
# It starts thousands of processes: 20 s on Linux, 340 to 530 s on the mini beside the rest of the unit job.
set_tests_properties(pld_graph_check_script_test PROPERTIES TIMEOUT 1800)

# The walk over every package at a landing's closed head (walk.py, the job package-walk), with a stand-in build.
add_test(NAME pld_graph_walk_test COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/walk_test.py")

# Only the CPU adoption test reads the filter's guarded sweep.
pld_graph_test(pld_graph_filter_adoption_test SOURCES filter_adoption_test.cpp DEPS pld_graph_check)
set_tests_properties(pld_graph_filter_adoption_test PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
