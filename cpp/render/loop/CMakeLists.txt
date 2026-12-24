# cpp/render/loop/ — C12 N4's third part (the plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md): the frame
# loop and the job scheduler. Beside the present path: nothing here includes or links cpp/rhi, cpp/render/frame,
# cpp/render/delegate or the present pld_media.
set(_pld_loop_prefix_map "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")  # the repository is public

# The scheduler core (S1): a deterministic state machine with no thread, clock or lock, and the sink interface's
# contract (sink.h).
pld_library(pld_loop SOURCES src/core.cpp)
target_compile_options(pld_loop PRIVATE ${_pld_loop_prefix_map})

# The model of the layer and the sinks the core is checked against (tests/model.h): in no production library.
add_library(pld_loop_model OBJECT tests/model.cpp)
target_link_libraries(pld_loop_model PUBLIC pld_loop)
target_compile_options(pld_loop_model PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})

# The model's worlds, its named cases and its mutants (M1). One binary (hand runs and the long job run it whole), run by
# ctest as shards: gtest's own sharding (GTEST_TOTAL_SHARDS, GTEST_SHARD_INDEX) gives each test, a world with its
# mutants and named cases, to exactly one shard, so the preset's ctest jobs run them across cores. Whole on one core the
# ASan model took 3383 s on palladion-eng3 at de0135ebf and 1871 s of the hosted gate's unit-sanitize. Each shard names
# its filter (`*`), so a GTEST_FILTER left in the environment cannot drop tests from it. pld_loop_model_shards_cover
# reads the shards as ctest registered them and fails unless they are indices 0 to N-1 of N, each once, each running
# this binary over every test: under gtest's sharding every test then runs in exactly one. It runs no shard and reads
# no shard's output, so it holds on a runner that runs only some of them (the hosted lanes split ctest's entries).
add_executable(pld_loop_model_test tests/model_test.cpp)
target_compile_options(pld_loop_model_test PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})
target_link_libraries(pld_loop_model_test PRIVATE pld_loop_model GTest::gtest_main)
target_compile_definitions(pld_loop_model_test PRIVATE
  PLD_LOOP_MODEL_KINDS="${CMAKE_CURRENT_SOURCE_DIR}/tests/model_kinds.txt")
# Under ASan the mutants are skipped (each still runs in its shard, as skipped): a mutant shows that a check catches a
# planted fault, a property of the checker that the release run shows, and ASan is here for memory errors on the
# worlds' own paths. Release runs every mutant.
# What a suite runs of it (2026-12-24; before, every release suite made the whole search, 2,034 s of a processor): each
# world to its budget, with 1,000 walks that keep one actor waiting, and all the mutants, 340 s. The whole search is
# PALLADION_LOOP_MODEL_WHOLE=1 in ctest's environment (tests/model.h). The hosted check sets it (ci/hosts.toml), so no
# head lands without it, and whoever changes the core or its model sets it by hand before handing the change on. What a
# share would not find, measured on the 208 mutants searched as it searches the worlds: 3 (SupersededLosesTurn,
# WaitSkipsRestart, ReclaimWakesAlways), and 13 without those walks. They in turn go past the bound of a world that doesn't
# close, so the whole search takes them there too.
if(PALLADION_SANITIZE)
  target_compile_definitions(pld_loop_model_test PRIVATE PLD_LOOP_MODEL_SKIP_MUTANTS=1)
endif()
set(_pld_loop_model_shards 17)
# The count and each shard's cap, from the times measured on palladion-eng3 (16 vCPUs, alone, the preset's 8 ctest
# jobs) at 6303975cc. gtest deals the tests to shards in their order, round robin, so the count is the one whose
# slowest shard is the slowest test, simulated from every test's measured time: the floor is release's
# Mutant.WinnerWaitsOnParked (67 s) and, with the sanitize build skipping mutants, NamedCase.RingCancelRevokeBounded
# (399 s under ASan; the next are NamedCase.CrossInstanceReader 257 s and NamedCase.CancelThenStale 199 s). 17 shards
# reach both floors. Measured at that count (cc0fa5a50): release 364 s over the shards, the slowest 78 s; ASan 2671 s,
# the slowest 412 s (shard 8: RingCancelRevokeBounded and its deal). Each shard's COST is its weight in ci/shards.toml
# for this build's preset, so ctest starts the long ones first even with no cost data (on a fresh build, by test
# number, the longest started last: 552 s of ASan wall), in the order a hosted slice's seeded cost data gives every
# other test (tools/lib/shard.py): ctest prefers a COST property to that file, so the two must agree. A test added
# ahead of these deals them again: remeasure when the slowest shard moves off its floor (the cover check holds
# whatever the deal; a stale COST costs only order). The deal can put two long tests in one shard, so what bounds a shard
# is each test's own length. With the readback-hold worlds the slowest is shard 3 in both builds: 79 s in release and
# 116 s under ASan on palladion-eng1 (8 at a time), where a hosted runner takes two to four times as long.
# Under the sanitizers the shards are the coverage run (PLD_LOOP_MODEL_COVERAGE=1, tests/model.h): each world to a
# budget (depth first to its state budget, then seeded walks to the end, the seeds printed), reported bounded, asserting
# coverage in place of closure: every transition kind its release run takes (tests/model_kinds.txt), every named
# witness, every class of end. ASan is there for memory errors in the code a world executes, not for depth; the
# whole search under ASan stays a hand run (PALLADION_LOOP_MODEL_WHOLE=1, without PLD_LOOP_MODEL_COVERAGE). The coverage run's bar (the
# coordinator's, 2026-12-16): the whole model under ASan at or below 850 core-seconds and no world past 200, judged on
# palladion-eng1 (AMD EPYC 9B45, Zen 5); a figure from palladion-eng3 (Zen 3) is divided by 1.40 first. It is
# 453 (634 on palladion-eng3), the longest test NamedCase.CrossInstanceReader at 33. It had reached 910 with the kinds
# that come late in a run bought by raising a world's budget; walks that keep one actor waiting reach nearly all of them
# (model_test.cpp, coverageBudget).
# Every model test runs the model itself: no leftover bound or manifest write from a hand run, and in release no
# coverage switch that would drop the mutants.
set(_pld_loop_unset "PLD_LOOP_MODEL_STATES=unset:;PLD_LOOP_MODEL_LONG=unset:;PLD_LOOP_MODEL_KINDS_WRITE=unset:;PLD_LOOP_MODEL_COVERAGE_STATES=unset:;PLD_LOOP_MODEL_COVERAGE_WALKS=unset:")
if(PALLADION_SANITIZE)
  set(_pld_loop_shard_env PLD_LOOP_MODEL_COVERAGE=1)
  set(_pld_loop_shard_timeout 1200)
  set(_pld_loop_weights "ctest.sanitize")
else()
  set(_pld_loop_shard_env)
  string(APPEND _pld_loop_unset ";PLD_LOOP_MODEL_COVERAGE=unset:")
  set(_pld_loop_shard_timeout 800)
  set(_pld_loop_weights "ctest.release")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/ci/shards.toml")
file(STRINGS "${CMAKE_SOURCE_DIR}/ci/shards.toml" _pld_loop_weight_lines)
set(_pld_loop_in_weights FALSE)
foreach(_pld_loop_line IN LISTS _pld_loop_weight_lines)
  if(_pld_loop_line MATCHES "^\\[(.*)\\]")
    string(COMPARE EQUAL "${CMAKE_MATCH_1}" "${_pld_loop_weights}" _pld_loop_in_weights)
  elseif(_pld_loop_in_weights AND _pld_loop_line MATCHES "^pld_loop_model_test_shard_([0-9]+) = ([0-9.]+)$")
    set(_pld_loop_cost_${CMAKE_MATCH_1} ${CMAKE_MATCH_2})
  endif()
endforeach()
math(EXPR _pld_loop_last_shard "${_pld_loop_model_shards} - 1")
foreach(i RANGE ${_pld_loop_last_shard})
  add_test(NAME pld_loop_model_test_shard_${i} COMMAND pld_loop_model_test --gtest_filter=*)
  set(_pld_loop_env GTEST_TOTAL_SHARDS=${_pld_loop_model_shards} GTEST_SHARD_INDEX=${i} ${_pld_loop_shard_env})
  set_tests_properties(pld_loop_model_test_shard_${i} PROPERTIES
    ENVIRONMENT "${_pld_loop_env}"
    ENVIRONMENT_MODIFICATION "${_pld_loop_unset}"
    TIMEOUT ${_pld_loop_shard_timeout})
  if(DEFINED _pld_loop_cost_${i})
    set_tests_properties(pld_loop_model_test_shard_${i} PROPERTIES COST ${_pld_loop_cost_${i}})
  endif()
endforeach()
# The coverage run in release too (the coordinator's mechanical check of the kinds manifest): a second family of the
# same shards with PLD_LOOP_MODEL_COVERAGE=1, so a regenerated manifest that some world's coverage budget cannot reach
# fails in the release unit job of the head that regenerates it, not first under the sanitizers. Its cost, measured on
# palladion-eng1 with the readback-hold worlds (8 at a time): 75 core-seconds summed, the longest test 12 s. The
# sanitize build's own shards are this run already, and so are the first family's without the whole search: there this
# one does nothing (PLD_LOOP_MODEL_BESIDE_WHOLE). The cover check proves this family as it proves the first (COVERAGE).
if(NOT PALLADION_SANITIZE)
  string(REPLACE ";PLD_LOOP_MODEL_COVERAGE=unset:" "" _pld_loop_cov_unset "${_pld_loop_unset}")
  foreach(i RANGE ${_pld_loop_last_shard})
    add_test(NAME pld_loop_model_coverage_shard_${i} COMMAND pld_loop_model_test --gtest_filter=*)
    set_tests_properties(pld_loop_model_coverage_shard_${i} PROPERTIES
      ENVIRONMENT "GTEST_TOTAL_SHARDS=${_pld_loop_model_shards};GTEST_SHARD_INDEX=${i};PLD_LOOP_MODEL_COVERAGE=1;PLD_LOOP_MODEL_BESIDE_WHOLE=1"
      ENVIRONMENT_MODIFICATION "${_pld_loop_cov_unset}"
      TIMEOUT 600)
  endforeach()
  set(_pld_loop_cover_coverage ON)
else()
  set(_pld_loop_cover_coverage OFF)
endif()
add_test(NAME pld_loop_model_shards_cover
  COMMAND ${CMAKE_COMMAND} -DCTEST=${CMAKE_CTEST_COMMAND} -DBUILD=${CMAKE_BINARY_DIR}
          -DBIN=$<TARGET_FILE:pld_loop_model_test> -DDIR=${CMAKE_CURRENT_BINARY_DIR}
          -DCOVERAGE=${_pld_loop_cover_coverage}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/shards_cover.cmake)
set_tests_properties(pld_loop_model_shards_cover PROPERTIES TIMEOUT 120)

# The production driver (engine.h): the core on threads against the layer and N3's instances.
find_package(Threads REQUIRED)
pld_library(pld_loop_engine SOURCES src/engine.cpp src/residents.cpp src/estimates.cpp PUBLIC_DEPS pld_loop pld_graph pld_gpu pld_render_context
  Threads::Threads DEPS pld_loop_outputs pld_render_tier0 pld_view3d_prepare pld_coverage2d_cpu)
target_compile_options(pld_loop_engine PRIVATE ${_pld_loop_prefix_map})

# The same core end to end on the trace device with N3's stand-in kinds (M1's trace-device runs): the concurrency tests
# the thread-sanitize job runs.
pld_test(pld_loop_trace_test SOURCES tests/trace_test.cpp
  DEPS pld_loop_engine pld_motion_composite pld_render_tier0 pld_view3d_prepare pld_graph_exec_kinds pld_graph_test_kinds
       pld_gpu_trace)
target_include_directories(pld_loop_trace_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/tests" src)
target_compile_options(pld_loop_trace_test PRIVATE ${_pld_loop_prefix_map})
set_tests_properties(pld_loop_trace_test PROPERTIES TIMEOUT 300)

# The resident store's client interface (the plan's "Residency and opened packages"): a header only, so that a producer
# (view3d's mesh residency) includes it without linking the loop. It links only the layer, the graph and the IR.
add_library(pld_loop_residency INTERFACE)
target_include_directories(pld_loop_residency INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_loop_residency INTERFACE pld_gpu pld_graph pld_ir)
pld_test(pld_loop_residency_test SOURCES tests/residency_test.cpp DEPS pld_loop_residency)

# The table of learned sizes by itself (src/capacities.h).
pld_test(pld_loop_capacities_test SOURCES tests/capacities_test.cpp DEPS pld_loop pld_graph)
target_include_directories(pld_loop_capacities_test PRIVATE src)

# Single-threaded real N3 walks against the independent bounded model.
add_executable(pld_loop_product_test tests/product_test.cpp)
target_link_libraries(pld_loop_product_test PRIVATE
  pld_loop_engine pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace GTest::gtest_main)
target_include_directories(pld_loop_product_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/tests" src)
target_compile_options(pld_loop_product_test PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})
add_test(NAME pld_loop_product_test COMMAND pld_loop_product_test --gtest_filter=ProductWalk.Divergences:ProductWalk.DeviceCreation)
if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  set(_walk_family Pilot)
else()
  set(_walk_family Exhaustive)
endif()
foreach(i RANGE 0 3)
  add_test(NAME pld_loop_product_test_shard_${i}
    COMMAND pld_loop_product_test --gtest_filter=ProductWalk.${_walk_family}${i})
  if(_walk_family STREQUAL "Exhaustive")
    add_test(NAME pld_loop_product_test_sample_${i} COMMAND pld_loop_product_test --gtest_filter=ProductWalk.Sample${i})
  endif()
endforeach()
# Vary the standing sample manually, with PLD_LOOP_PRODUCT_SEED to replay.
add_custom_target(pld_loop_product_sample
  COMMAND pld_loop_product_test --gtest_also_run_disabled_tests --gtest_filter=ProductWalk.DISABLED_ManualSample
  DEPENDS pld_loop_product_test VERBATIM)

# The ported readback sinks (pld_loop_sinks, in cpp/media) through the engine and the readback hold on the trace device
# (M1's sinks; S2, S7). Its FFV1 runs need the pinned ffmpeg and ffprobe, which tools/env puts on the path.
pld_test(pld_loop_sinks_test SOURCES tests/sinks_test.cpp
  DEPS pld_loop_engine pld_loop_sinks pld_loop_outputs pld_loop_output_reference pld_motion_composite pld_render_context
       pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
target_include_directories(pld_loop_sinks_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/tests")
target_compile_options(pld_loop_sinks_test PRIVATE ${_pld_loop_prefix_map})
set_tests_properties(pld_loop_sinks_test PROPERTIES TIMEOUT 300)

# The output kinds (S16): engine.out.rgba8, engine.out.nv12 and engine.out.surface, their kernels in shaders/loop. They
# read the composite's picture form by name (pld_render_context's header) and link no producer.
pld_library(pld_loop_outputs SOURCES src/outputs.cpp src/output_blocks.cpp PUBLIC_DEPS pld_graph pld_gpu DEPS pld_loop_shaders pld_render_context pld_motion_composite)
target_compile_options(pld_loop_outputs PRIVATE ${_pld_loop_prefix_map})

# The composite and an output kind in one pass (fused_outputs.h): fused forms over the kinds above and the composite.
pld_library(pld_loop_fused_outputs SOURCES src/fused_outputs.cpp PUBLIC_DEPS pld_loop_outputs
  DEPS pld_loop_fused_shaders pld_motion_composite)
target_compile_options(pld_loop_fused_outputs PRIVATE ${_pld_loop_prefix_map})

# The finish (finish.h): bloom, halation, grade, grain, and its fused forms over the output kinds.
pld_library(pld_loop_finish SOURCES src/finish.cpp PUBLIC_DEPS pld_loop_outputs DEPS pld_loop_finish_shaders pld_motion_composite)
target_compile_options(pld_loop_finish PRIVATE ${_pld_loop_prefix_map})

# Two finished pictures mixed, for a film's passages (mix.h).
pld_library(pld_loop_mix SOURCES src/mix.cpp PUBLIC_DEPS pld_graph pld_gpu DEPS pld_loop_mix_shaders pld_loop_outputs pld_render_context)
target_compile_options(pld_loop_mix PRIVATE ${_pld_loop_prefix_map})

# The kinds' independent CPU reference (tests/output_reference.h), in no production library.
add_library(pld_loop_output_reference STATIC tests/output_reference.cpp)
target_link_libraries(pld_loop_output_reference PUBLIC pld_ir)
target_compile_options(pld_loop_output_reference PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})

# On the trace device and the CPU: the kinds' registration, their Costs against what they dispatch (the drift tests),
# the surface binding and its HandOff, the engine's surface for a surface root, and the proof of the sRGB threshold
# table against the reference over every binary32 in [0, 1] (in release; a stride and every threshold's neighbours under
# the sanitizers).
pld_test(pld_loop_output_test SOURCES tests/output_test.cpp
  DEPS pld_loop_outputs pld_loop_fused_outputs pld_loop_mix pld_loop_mix_shaders pld_loop_output_reference pld_loop_shaders pld_loop_fused_shaders pld_loop_check_shaders pld_loop_engine pld_motion_composite pld_render_context
       pld_gpu_trace pld_graph_exec_kinds pld_graph_test_kinds Threads::Threads)
target_include_directories(pld_loop_output_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/tests")
target_compile_options(pld_loop_output_test PRIVATE ${_pld_loop_prefix_map})
target_compile_definitions(pld_loop_output_test PRIVATE
  PLD_LOOP_SRGB_THRESHOLDS="${CMAKE_SOURCE_DIR}/shaders/loop/srgb_thresholds.slang"
  PLD_LOOP_SRGB_SEGMENTS="${CMAKE_SOURCE_DIR}/shaders/loop/srgb_segments.slang")
if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  target_compile_definitions(pld_loop_output_test PRIVATE PLD_LOOP_OUTPUT_WALK_STRIDE=97)
endif()
set_tests_properties(pld_loop_output_test PROPERTIES TIMEOUT 300)

# The mix on the trace device and the CPU: what its frames share, its cut, and the reference's curve.
pld_test(pld_loop_mix_test SOURCES tests/mix_test.cpp
  DEPS pld_loop_mix pld_loop_outputs pld_loop_fused_outputs pld_loop_output_reference pld_motion_composite pld_render_context pld_gpu_trace)
target_compile_options(pld_loop_mix_test PRIVATE ${_pld_loop_prefix_map})

# On a GPU (lavapipe, the mini, the L4): each kind's bytes equal the reference's exactly, at the fixture extents (1366
# wide, odd widths and heights, the last chunk's guard), whole and cut into chunks; and each fused form's equal the
# bytes of the chain it replaces.
pld_test(pld_loop_output_gpu_test SOURCES tests/output_gpu_test.cpp tests/output_fused_gpu_test.cpp tests/mix_gpu_test.cpp
  DEPS pld_loop_outputs pld_loop_fused_outputs pld_loop_mix pld_motion_composite pld_loop_output_reference pld_loop_check_shaders pld_loop_present_shaders pld_render_context
       pld_gpu_testkit LABELS gpu)
target_compile_options(pld_loop_output_gpu_test PRIVATE ${_pld_loop_prefix_map})
set_tests_properties(pld_loop_output_gpu_test PROPERTIES TIMEOUT 600)
# Both GPU tests here open their device with validation, and Metal reads its switches when the process starts.
set(_pld_loop_metal_validation "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
if(APPLE)
  set_tests_properties(pld_loop_output_gpu_test PROPERTIES ENVIRONMENT "${_pld_loop_metal_validation}")
endif()

# The finish's own reference (tests/finish_reference.h), in no production library.
add_library(pld_loop_finish_reference STATIC tests/finish_reference.cpp)
target_link_libraries(pld_loop_finish_reference PUBLIC pld_loop_finish pld_loop_output_reference PRIVATE Threads::Threads)
target_compile_options(pld_loop_finish_reference PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})
set(_pld_loop_finish_deps pld_loop_finish pld_loop_finish_reference pld_loop_check_shaders pld_motion_composite pld_render_context pld_gpu_testkit)
pld_test(pld_loop_finish_test SOURCES tests/finish_test.cpp DEPS ${_pld_loop_finish_deps})
target_compile_options(pld_loop_finish_test PRIVATE ${_pld_loop_prefix_map})
pld_test(pld_loop_finish_gpu_test SOURCES tests/finish_gpu_test.cpp DEPS ${_pld_loop_finish_deps} LABELS gpu)
target_compile_options(pld_loop_finish_gpu_test PRIVATE ${_pld_loop_prefix_map})
set_tests_properties(pld_loop_finish_gpu_test PROPERTIES TIMEOUT 900)
if(APPLE)
  set_tests_properties(pld_loop_finish_gpu_test PROPERTIES ENVIRONMENT "${_pld_loop_metal_validation}")
endif()

# The finish of a picture from a file, and what each of its passes takes (by hand, on a GPU).
add_executable(pld-finish-run tests/finish_run.cpp)
target_link_libraries(pld-finish-run PRIVATE ${_pld_loop_finish_deps})
target_compile_options(pld-finish-run PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})
set_target_properties(pld-finish-run PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The conversion's identity case, the one test here that links the present path (pld_media, and through it cpp/rhi), as
# a baseline only ("Beside, not on top"): the kinds' matrix rows held to videoTags (gated), and the present Converter's
# NV12 against the kinds' bytes on a GPU (reported, not gated).
pld_test(pld_loop_output_baseline_test SOURCES tests/output_baseline_test.cpp
  DEPS pld_loop_outputs pld_loop_output_reference pld_media LABELS gpu)
target_include_directories(pld_loop_output_baseline_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/media/src")
target_compile_options(pld_loop_output_baseline_test PRIVATE ${_pld_loop_prefix_map})
if(APPLE)
  set_tests_properties(pld_loop_output_baseline_test PROPERTIES ENVIRONMENT "${_pld_loop_metal_validation}")
endif()
