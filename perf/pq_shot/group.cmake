# Append this include after opening.cmake in cpp/render/regions/CMakeLists.txt
# on ad9c1ae47 plus the private N1 gather adapter. No graph/runtime changes.
include_guard(GLOBAL)
set(group_n1 "${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1")
include("${group_n1}/gather.cmake")
add_executable(pq-group-test EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/group_test.cpp" "${group_n1}/gather_test.cpp")
# Let pq-gather export its generated opening.h before the N1 source
# directory. Both N1 and regions/tests have a w_math.h.
target_include_directories(pq-group-test PRIVATE "${CMAKE_SOURCE_DIR}")
target_compile_options(pq-group-test PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-group-test PRIVATE pq-gather GTest::gtest_main)
set_target_properties(pq-group-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
