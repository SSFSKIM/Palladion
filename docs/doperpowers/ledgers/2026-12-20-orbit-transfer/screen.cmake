# Independent CPU-only test executable at e4960e866. Include once after
# perf/tools/w3d and cpp/render/tier0. No native test or shader targets.
add_executable(pld-orbit-screen EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/screen.cpp")
target_link_libraries(pld-orbit-screen PRIVATE pld_perf_w3d pld_render_tier0_overlay)
target_compile_features(pld-orbit-screen PRIVATE cxx_std_20)
set_target_properties(pld-orbit-screen PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
