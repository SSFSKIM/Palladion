# spikes/tier0n/g2/ — G2: a GPU-shaped Tier 0 for the round with byte identity lifted (notes/g2.md). The CPU model of
# its exact function (src/model.h) is the oracle its kernels must equal byte for byte.
pld_library(tier0n_g2_model SOURCES src/model.cpp PUBLIC_DEPS pld_render_tier0 tier0n_judge)
target_include_directories(tier0n_g2_model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
add_executable(tier0n-g2-model src/model_main.cpp)
target_compile_options(tier0n-g2-model PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-g2-model PRIVATE tier0n_g2_model tier0n_judge)
set_target_properties(tier0n-g2-model PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
