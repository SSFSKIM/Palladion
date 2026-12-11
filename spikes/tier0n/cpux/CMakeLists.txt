# spikes/tier0n/cpux/ — a CPU executor of G2's function, built for speed, whose frames equal G2's model byte for byte
# (notes/cpux.md; spike/tier0-native, never landed).
pld_library(tier0n_cpux SOURCES src/cpux.cpp src/lanes.cpp src/flat.cpp PUBLIC_DEPS pld_render_tier0 tier0n_cpu tier0n_judge)
target_include_directories(tier0n_cpux PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
                           PRIVATE "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src")  # denorm.h
add_executable(tier0n-cpux tools/main.cpp)
target_compile_options(tier0n-cpux PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-cpux PRIVATE tier0n_cpux tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl)
set_target_properties(tier0n-cpux PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# the same with cycle counters in the coverage phase (profiling only; x86)
pld_library(tier0n_cpux_prof SOURCES src/cpux.cpp src/lanes.cpp src/flat.cpp PUBLIC_DEPS pld_render_tier0 tier0n_cpu tier0n_judge)
target_include_directories(tier0n_cpux_prof PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
                           PRIVATE "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src")
target_compile_definitions(tier0n_cpux_prof PRIVATE CPUX_PROF=1)
add_executable(tier0n-cpux-prof tools/main.cpp)
target_link_libraries(tier0n-cpux-prof PRIVATE tier0n_cpux_prof tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl)
set_target_properties(tier0n-cpux-prof PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# the mixed row: G2 on the GPU and the executor on the cores in one render (tools/mixed.cpp); the CPU path needs G2's
# upload_records (the composite-only entry over records written elsewhere)
add_executable(tier0n-mixed tools/mixed.cpp)
target_compile_options(tier0n-mixed PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-mixed PRIVATE tier0n_cpux tier0n_g2 tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl
                                           pld_render_tier0)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src/g2.h")
file(READ "${CMAKE_SOURCE_DIR}/spikes/tier0n/g2/src/g2.h" _g2h)
string(FIND "${_g2h}" "upload_records" _g2up)
if(NOT _g2up EQUAL -1)
  target_compile_definitions(tier0n-mixed PRIVATE G2_HAS_UPLOAD_RECORDS=1)
endif()
set_target_properties(tier0n-mixed PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
