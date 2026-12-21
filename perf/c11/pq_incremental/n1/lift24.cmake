# Linux-only private trial. Include after the motion sweep and holdout slice.
add_executable(pq-lift24 EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/lift24.cpp"
  $<TARGET_OBJECTS:pq-holdout-slice>)
target_include_directories(pq-lift24 PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_SOURCE_DIR}"
  "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src" "${CMAKE_SOURCE_DIR}/perf/pq_shot")
target_compile_options(pq-lift24 PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-lift24 PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
  pld_render_tier0 zstd::libzstd_static)
set_target_properties(pq-lift24 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
