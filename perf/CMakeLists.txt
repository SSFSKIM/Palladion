# perf/ — owner K9 (C1 FD2), except perf/tools/pdl (K5) and perf/tools/w3d (K6),
# which the top-level build adds itself. A stub from K0.
add_custom_target(pld_perf)

# The frame cache's cost per frame (K9.c): pld-cache-cost, a timed tool run by hand or under a
# machine's measurement lock; it renders in process with its own epoch and cache root.
add_executable(pld-cache-cost tools/cache/pld_cache_cost.cpp)
target_compile_options(pld-cache-cost PRIVATE -Wall -Wextra)
target_link_libraries(pld-cache-cost PRIVATE pld_render_delegate pld_daemon_core)  # its own build id
set_target_properties(pld-cache-cost PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
