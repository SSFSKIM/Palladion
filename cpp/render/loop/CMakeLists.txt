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
# runs the coverage run (PLD_LOOP_MODEL_COVERAGE=1, tests/model.h): each world to a budget (depth first to its state
# budget, then seeded walks to the end, the seeds printed), reported bounded, asserting coverage in place of closure:
# every transition kind its release run takes (tests/model_kinds.txt), every named witness, every class of end. ASan is
# there for memory errors in the code a world executes, not for depth. The exhaustive ASan run stays a hand run on
# palladion-eng3 (the binary per shard without PLD_LOOP_MODEL_COVERAGE), required at a head offered for landing that
# changes the core or the model. Each shard's cap, from times measured on palladion-eng1 (16 vCPUs, unloaded, the
# preset's 8 ctest jobs) at 3c547b5a6 with 12 shards: release 84 s whole, the slowest shard 58 s; exhaustive ASan 872 s
# whole, the slowest shard 595 s.
# The coverage run's budget (the coordinator's bar, as ruled at 15:55Z on 2026-12-16): the whole model under ASan at or
# below 850 core-seconds, raised from about 450-600 so per-world budgets could meet the coverage assertion; no single
# world past 200 core-seconds, both judged on palladion-eng1 (AMD EPYC 9B45, Zen 5), where the bar was set. Measured at
# f4ef1e9c6 on palladion-eng1 (16 vCPUs, the preset's 8 ctest jobs, nothing else of this lane running there; other
# users' load not controlled): 149 s whole, 728 core-seconds summed over the tests. Per world (core-seconds): edit-parks-behind-master 149 (its whole space), edit-reserve-forms 78 (none/2 at a
# million), cross-instance-reader 70, queued-x-stage-y/early-room-retired 64, empty-after-refusal 32 (its whole space),
# pack-quarantine-retry 30, lent-master-over-backlog 27, producer-parks-under-waiting-winner 24, pool-lends-larger-chunk
# 22, winner-on-producer-waiting-on-claim 20, winner-on-two-neighbours 20, winner-reads-submitted-sibling keep-clean 15;
# the other 95 tests 177 together. The two costliest run as tests of their own (below); the slowest test is
# edit-parks-behind-master's own at 149 s. Release at the same head: 111 s whole. At 783239ea2 (the third form's worlds
# added, about 10 core-seconds together): 729 core-seconds on palladion-eng1, the largest world edit-parks-behind-master
# at 158; the same tree on palladion-eng3 (AMD EPYC 7B13, Zen 3) 1,024 and 216, a ratio of 1.40: a figure measured on
# palladion-eng3 is divided by 1.40 before it is judged against the bar.
if(PALLADION_SANITIZE)
  set(_pld_loop_shard_timeout 1800)
  set(_pld_loop_shard_env PLD_LOOP_MODEL_COVERAGE=1)
else()
  set(_pld_loop_shard_timeout 600)
  set(_pld_loop_shard_env)
endif()
# The model's two costliest worlds under ASan run as tests of their own, so no shard's wall time is the sum of both, and
# so does cover-same-stream, the costliest in release (four million transitions, then as many under its revert: 91 s
# on palladion-eng1 at 892042cbb under other users' load); the shards run every other test (GTEST_FILTER's negative
# pattern), and the cover check proves each test runs once.
set(_pld_loop_own_tests NamedCase.QueuedXStageYEarlyRoomRetired Classes.EditParksBehindMaster Review4.CoverSameStream)
list(JOIN _pld_loop_own_tests ":" _pld_loop_own_filter)
# Every model test runs the selection the cover check proves, and the model itself (no manifest-only run, no leftover
# bound or manifest write from a hand run).
set(_pld_loop_unset "PLD_LOOP_SHARD_MANIFEST=unset:;PLD_LOOP_MODEL_STATES=unset:;PLD_LOOP_MODEL_LONG=unset:;PLD_LOOP_MODEL_KINDS_WRITE=unset:;PLD_LOOP_MODEL_COVERAGE_STATES=unset:;PLD_LOOP_MODEL_COVERAGE_WALKS=unset:")
if(NOT PALLADION_SANITIZE)
  # Release explores exhaustively: a coverage switch left from a hand run must not turn it into a budget.
  string(APPEND _pld_loop_unset ";PLD_LOOP_MODEL_COVERAGE=unset:")
endif()
math(EXPR _pld_loop_last_shard "${_pld_loop_model_shards} - 1")
foreach(i RANGE ${_pld_loop_last_shard})
  add_test(NAME pld_loop_model_test_shard_${i} COMMAND pld_loop_model_test)
  set(_pld_loop_env GTEST_TOTAL_SHARDS=${_pld_loop_model_shards} GTEST_SHARD_INDEX=${i} GTEST_FILTER=-${_pld_loop_own_filter}
      ${_pld_loop_shard_env})
  set_tests_properties(pld_loop_model_test_shard_${i} PROPERTIES
    ENVIRONMENT "${_pld_loop_env}"
    ENVIRONMENT_MODIFICATION "${_pld_loop_unset}"
    TIMEOUT ${_pld_loop_shard_timeout})
endforeach()
foreach(t IN LISTS _pld_loop_own_tests)
  string(REPLACE "." "_" _pld_loop_own_name "${t}")
  add_test(NAME pld_loop_model_test_own_${_pld_loop_own_name} COMMAND pld_loop_model_test)
  set(_pld_loop_env GTEST_FILTER=${t} ${_pld_loop_shard_env})
  set_tests_properties(pld_loop_model_test_own_${_pld_loop_own_name} PROPERTIES
    ENVIRONMENT "${_pld_loop_env}"
    ENVIRONMENT_MODIFICATION "GTEST_TOTAL_SHARDS=unset:;GTEST_SHARD_INDEX=unset:;${_pld_loop_unset}"
    TIMEOUT ${_pld_loop_shard_timeout})
endforeach()
# The coverage run in release too (the coordinator's mechanical check of the kinds manifest): the same shards and own
# tests with PLD_LOOP_MODEL_COVERAGE=1, so a regenerated manifest that some world's coverage budget cannot reach fails
# in the release unit job of the head that regenerates it, not first under the sanitizers. Its cost, measured on
# palladion-eng3 at 786b545e8 (8 at a time, unloaded): 43 s wall, 128 core-seconds summed over its tests, the largest
# cover-same-stream at 38 s. The sanitize build's own shards are this run already.
if(NOT PALLADION_SANITIZE)
  string(REPLACE ";PLD_LOOP_MODEL_COVERAGE=unset:" "" _pld_loop_cov_unset "${_pld_loop_unset}")
  foreach(i RANGE ${_pld_loop_last_shard})
    add_test(NAME pld_loop_model_coverage_shard_${i} COMMAND pld_loop_model_test)
    set_tests_properties(pld_loop_model_coverage_shard_${i} PROPERTIES
      ENVIRONMENT "GTEST_TOTAL_SHARDS=${_pld_loop_model_shards};GTEST_SHARD_INDEX=${i};GTEST_FILTER=-${_pld_loop_own_filter};PLD_LOOP_MODEL_COVERAGE=1"
      ENVIRONMENT_MODIFICATION "${_pld_loop_cov_unset}"
      TIMEOUT 600)
  endforeach()
  foreach(t IN LISTS _pld_loop_own_tests)
    string(REPLACE "." "_" _pld_loop_own_name "${t}")
    add_test(NAME pld_loop_model_coverage_own_${_pld_loop_own_name} COMMAND pld_loop_model_test)
    set_tests_properties(pld_loop_model_coverage_own_${_pld_loop_own_name} PROPERTIES
      ENVIRONMENT "GTEST_FILTER=${t};PLD_LOOP_MODEL_COVERAGE=1"
      ENVIRONMENT_MODIFICATION "GTEST_TOTAL_SHARDS=unset:;GTEST_SHARD_INDEX=unset:;${_pld_loop_cov_unset}"
      TIMEOUT 600)
  endforeach()
endif()
add_test(NAME pld_loop_model_shards_cover
  COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:pld_loop_model_test> -DSHARDS=${_pld_loop_model_shards}
          "-DOWN=${_pld_loop_own_filter}" -DDIR=${CMAKE_CURRENT_BINARY_DIR}/model_shards
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/shards_cover.cmake)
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

# The resident store's client interface (the plan's "Residency and opened packages"): a header only, so that a producer
# (view3d's mesh residency) includes it without linking the loop. It links only the layer, the graph and the IR.
add_library(pld_loop_residency INTERFACE)
target_include_directories(pld_loop_residency INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(pld_loop_residency INTERFACE pld_gpu pld_graph pld_ir)
pld_test(pld_loop_residency_test SOURCES tests/residency_test.cpp DEPS pld_loop_residency)
