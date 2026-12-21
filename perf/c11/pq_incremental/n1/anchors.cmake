# Include after progress.cmake: reuse its SHA-guarded pre-outline bridge.
add_executable(pq-anchors EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/anchors.cpp"
  $<TARGET_OBJECTS:pq-holdout-slice>)
target_include_directories(pq-anchors PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_SOURCE_DIR}"
  "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src" "${CMAKE_SOURCE_DIR}/perf/pq_shot")
target_compile_options(pq-anchors PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-anchors PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve
  pld_render_tier0 zstd::libzstd_static)
set_target_properties(pq-anchors PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
