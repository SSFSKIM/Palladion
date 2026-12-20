# Included after group.cmake and the standalone private driver target.
# Use the same SHA-guarded arithmetic fragments; no grid or gather link.
target_include_directories(pq-motion-test PRIVATE
  "${CMAKE_SOURCE_DIR}/perf/pq_shot" "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
target_compile_options(pq-motion-test PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
if(COMMAND pq_motion_producer)
  include("${CMAKE_CURRENT_LIST_DIR}/illustration.cmake")
endif()

if(TARGET n1_borrow)
  target_sources(pq-motion-test PRIVATE "${delivery}/tangent_sparse_test.cpp")
endif()
target_sources(pq-motion-test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/screen_edge_test.cpp")
