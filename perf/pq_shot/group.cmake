# Append this include after opening.cmake in cpp/render/regions/CMakeLists.txt
# on ad9c1ae47 plus the private N1 gather adapter. No graph/runtime changes.
include_guard(GLOBAL)
set(group_n1 "${CMAKE_SOURCE_DIR}/perf/c11/pq_incremental/n1")
include("${group_n1}/gather.cmake")
add_executable(pq-group-test EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/group_test.cpp" "${group_n1}/gather_test.cpp")
# Keep the scalar control and the retained mirror on the same pinned
# arithmetic. Only substitute the rank read (also counts payloads).
function(group_pixel)
  set(src "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src/resolve.cpp")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
  file(SHA256 "${src}" sha)
  if(NOT sha STREQUAL "5b4644483f2641dbb663fd6c10450364619aafb4bc6854c9ccd0ebc2e52dc3c0")
    message(FATAL_ERROR "Review the direct lane pixel seams")
  endif()
  file(READ "${src}" body)
  string(FIND "${body}" "namespace {" a)
  string(FIND "${body}" "void resolve(const StripBuffer&" b)
  string(FIND "${body}" "const bool simple = " c)
  string(FIND "${body}" "size_t o = size_t(py)" d)
  math(EXPR n "${b}-${a}")
  math(EXPR m "${d}-${c}")
  string(SUBSTRING "${body}" ${a} ${n} state)
  string(SUBSTRING "${body}" ${c} ${m} pixel)
  string(REPLACE "fb.paints[w0 >> 16]" "lookup(fb,w0 >> 16,op,simple,r)" pixel "${pixel}")
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-group-state.inc" CONTENT "@state@" @ONLY)
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-group-pixel.inc" CONTENT "@pixel@" @ONLY)

  # The transposed arm runs coverage once, then applies that SAME
  # coverage to each nominated pose, in original command order.
  string(FIND "${body}" "const uint32_t* M = nullptr;" cov)
  string(FIND "${body}" "if (simple) {" apply)
  string(FIND "${body}" "          }\n          float acc[4]" close)
  string(FIND "${body}" "float acc[4] =" reduce)
  math(EXPR count "${apply}-${cov}")
  string(SUBSTRING "${body}" ${cov} ${count} coverage)
  string(REPLACE "M = &fb.data[dbase + off + (col * 4 + uint32_t(ly)) * kWords];"
    "std::memcpy(pair,&fb.data[dbase + off + (col * 4 + uint32_t(ly)) * kWords],sizeof(pair)); M=pair;"
    coverage "${coverage}")
  math(EXPR count "${close}-${apply}")
  string(SUBSTRING "${body}" ${apply} ${count} blend)
  math(EXPR count "${d}-${reduce}")
  string(SUBSTRING "${body}" ${reduce} ${count} finish)
  foreach(name IN ITEMS coverage blend finish)
    set(slice "${${name}}")
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-group-${name}.inc" CONTENT "@slice@" @ONLY)
  endforeach()
endfunction()
group_pixel()
# Let pq-gather export its generated opening.h before the N1 source
# directory. Both N1 and regions/tests have a w_math.h.
target_include_directories(pq-group-test PRIVATE "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
target_compile_options(pq-group-test PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-group-test PRIVATE pq-gather GTest::gtest_main)
set_target_properties(pq-group-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
