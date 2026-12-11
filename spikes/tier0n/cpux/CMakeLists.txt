# spikes/tier0n/cpux/ — a CPU executor of G2's function, built for speed, whose frames equal G2's model byte for byte
# (notes/cpux.md; spike/tier0-native, never landed).
pld_library(tier0n_cpux SOURCES src/cpux.cpp PUBLIC_DEPS pld_render_tier0 tier0n_cpu tier0n_judge)
target_include_directories(tier0n_cpux PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_executable(tier0n-cpux tools/main.cpp)
target_compile_options(tier0n-cpux PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-cpux PRIVATE tier0n_cpux tier0n_g2_model tier0n_cpu tier0n_judge pld_perf_pdl)
set_target_properties(tier0n-cpux PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
