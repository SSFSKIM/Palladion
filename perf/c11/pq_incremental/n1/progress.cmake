# Include after refine.cmake in the Linux motion.cmake block.
include("${CMAKE_SOURCE_DIR}/perf/pq_shot/progress_gate.cmake")
foreach(target IN ITEMS pq-progress pq-direct24)
  add_executable(${target} EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/progress.cpp"
    $<TARGET_OBJECTS:pq-holdout-slice>)
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_SOURCE_DIR}"
    "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src" "${CMAKE_SOURCE_DIR}/perf/pq_shot")
  target_compile_options(${target} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(${target} PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
  set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endforeach()
target_link_libraries(pq-progress PRIVATE zstd::libzstd_static)
target_compile_definitions(pq-direct24 PRIVATE PQ_DIRECT24=1)
