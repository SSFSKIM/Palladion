# Include after refine.cmake in the Linux motion.cmake block.
include("${CMAKE_SOURCE_DIR}/perf/pq_shot/progress_gate.cmake")
add_executable(pq-progress EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/progress.cpp"
  $<TARGET_OBJECTS:pq-holdout-slice>)
target_include_directories(pq-progress PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_SOURCE_DIR}"
  "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src" "${CMAKE_SOURCE_DIR}/perf/pq_shot")
target_compile_options(pq-progress PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-progress PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
  pld_render_tier0 zstd::libzstd_static)
set_target_properties(pq-progress PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
