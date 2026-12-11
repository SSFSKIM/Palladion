# Shared by the spike's workstreams: workload loading through production's PDL importer, and the
# semantic comparison of strip buffers (the cheapest strong check: same per-pixel commands and data).
pld_library(tier0n_common SOURCES src/compare.cpp PUBLIC_DEPS pld_perf_pdl pld_render_tier0)
add_executable(tier0n-selfcheck src/selfcheck.cpp)
target_link_libraries(tier0n-selfcheck PRIVATE tier0n_common)
set_target_properties(tier0n-selfcheck PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(tier0n-abut-classes src/abut_classes.cpp)
target_link_libraries(tier0n-abut-classes PRIVATE tier0n_common)
set_target_properties(tier0n-abut-classes PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(tier0n-anchor-check src/anchor_check.cpp)
target_link_libraries(tier0n-anchor-check PRIVATE tier0n_common)
set_target_properties(tier0n-anchor-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
