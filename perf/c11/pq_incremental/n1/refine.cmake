# Include alongside shape.cmake in the Linux motion.cmake block. The
# private evaluator object, stock scalar and guarded decode are reused.
add_executable(pq-refine EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/refine.cpp"
  $<TARGET_OBJECTS:pq-holdout-slice>)
target_include_directories(pq-refine PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_SOURCE_DIR}"
  "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src" "${CMAKE_SOURCE_DIR}/perf/pq_shot")
target_compile_options(pq-refine PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-refine PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
  pld_render_tier0 zstd::libzstd_static)
set_target_properties(pq-refine PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
