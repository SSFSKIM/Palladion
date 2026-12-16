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

# The model's worlds, its named cases and its mutants (M1). One binary (the long job and hand runs run it whole), run
# by ctest as shards: gtest's own sharding (GTEST_TOTAL_SHARDS, GTEST_SHARD_INDEX) gives each test, a world with its
# mutants and named cases, to exactly one shard, so the preset's ctest jobs run them across cores. Whole on one core
# the model outgrew ctest's caps under gate load (release past 600 s at 4ef00e33d on palladion-cpu, ASan past 3600 s
# at 487666d5a). pld_loop_model_shards_cover fails if a test is in no shard or in two.
add_executable(pld_loop_model_test tests/model_test.cpp)
target_compile_options(pld_loop_model_test PRIVATE -Wall -Wextra ${_pld_loop_prefix_map})
target_link_libraries(pld_loop_model_test PRIVATE pld_loop_model GTest::gtest_main)
target_compile_definitions(pld_loop_model_test PRIVATE
  PLD_LOOP_MODEL_KINDS="${CMAKE_CURRENT_SOURCE_DIR}/tests/model_kinds.txt")
set(_pld_loop_model_shards 16)
# Release explores every world exhaustively to its bound: it checks every world's logic. Under the sanitizers the gate
# runs the coverage run (PLD_LOOP_MODEL_COVERAGE=1, tests/model.h): each world to a budget (breadth first to its state
# budget, then seeded walks to the end, the seeds printed), reported bounded, asserting coverage in place of closure:
# every transition kind its release run takes (tests/model_kinds.txt), every named witness, every class of end. ASan is
# there for memory errors in the code a world executes, not for depth. The exhaustive ASan run stays a hand run on
# palladion-eng3 (the binary per shard without PLD_LOOP_MODEL_COVERAGE), required at a head offered for landing that
# changes the core or the model. Each shard's cap, from times measured on palladion-eng1 (16 vCPUs, unloaded, the
# preset's 8 ctest jobs) at 3c547b5a6 with 12 shards: release 84 s whole, the slowest shard 58 s; exhaustive ASan 872 s
# whole, the slowest shard 595 s.
# The coverage run at 0d5c32ee7 on palladion-eng1 (the same 8 ctest jobs): 195 s whole, the slowest shard 196 s
# (edit-parks-behind-master 127 s, its whole space, and queued-x-stage-y/early-room-retired 59 s), 522 core-seconds over
# all shards, at or below the release model's (the coordinator's bar: about 450 to 600); release 96 s whole.
if(PALLADION_SANITIZE)
  set(_pld_loop_shard_timeout 1800)
  set(_pld_loop_shard_env PLD_LOOP_MODEL_COVERAGE=1)
else()
  set(_pld_loop_shard_timeout 600)
  set(_pld_loop_shard_env)
endif()
math(EXPR _pld_loop_last_shard "${_pld_loop_model_shards} - 1")
foreach(i RANGE ${_pld_loop_last_shard})
  add_test(NAME pld_loop_model_test_shard_${i} COMMAND pld_loop_model_test)
  set(_pld_loop_env GTEST_TOTAL_SHARDS=${_pld_loop_model_shards} GTEST_SHARD_INDEX=${i} ${_pld_loop_shard_env})
  set_tests_properties(pld_loop_model_test_shard_${i} PROPERTIES
    ENVIRONMENT "${_pld_loop_env}"
    # The shards run the selection the cover check proves: the whole suite, and the model itself (no inherited filter,
    # no manifest-only run, no leftover bound or manifest write from a hand run).
    ENVIRONMENT_MODIFICATION "GTEST_FILTER=unset:;PLD_LOOP_SHARD_MANIFEST=unset:;PLD_LOOP_MODEL_STATES=unset:;PLD_LOOP_MODEL_LONG=unset:;PLD_LOOP_MODEL_KINDS_WRITE=unset:"
    TIMEOUT ${_pld_loop_shard_timeout})
endforeach()
add_test(NAME pld_loop_model_shards_cover
  COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:pld_loop_model_test> -DSHARDS=${_pld_loop_model_shards}
          -DDIR=${CMAKE_CURRENT_BINARY_DIR}/model_shards -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/shards_cover.cmake)
set_tests_properties(pld_loop_model_shards_cover PROPERTIES TIMEOUT 120)

# The production driver (engine.h): the core on threads against the layer and N3's instances.
find_package(Threads REQUIRED)
pld_library(pld_loop_engine SOURCES src/engine.cpp src/estimates.cpp PUBLIC_DEPS pld_loop pld_graph pld_gpu Threads::Threads)
target_compile_options(pld_loop_engine PRIVATE ${_pld_loop_prefix_map})

# The same core end to end on the trace device with N3's stand-in kinds (M1's trace-device runs): the concurrency tests
# the thread-sanitize job runs.
pld_test(pld_loop_trace_test SOURCES tests/trace_test.cpp
  DEPS pld_loop_engine pld_graph_exec_kinds pld_graph_test_kinds pld_gpu_trace)
target_include_directories(pld_loop_trace_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/graph/tests")
target_compile_options(pld_loop_trace_test PRIVATE ${_pld_loop_prefix_map})
set_tests_properties(pld_loop_trace_test PROPERTIES TIMEOUT 300)
