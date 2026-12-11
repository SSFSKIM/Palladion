# spikes/tier0n/g2diff/ — G2 against production, pixel by pixel: the differences by cause, the worst pixels against
# the exact-area reference, and a viewing set (src/diag.h). Diagnostic only: G2's model and production are linked
# as they are, and the diagnostic's copy of G2's rules is checked against the real model at every pixel.
pld_library(tier0n_g2diff SOURCES src/diag.cpp PUBLIC_DEPS tier0n_g2_model tier0n_judge pld_render_tier0)
target_include_directories(tier0n_g2diff PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
add_executable(tier0n-g2-diff src/main.cpp)
target_compile_options(tier0n-g2-diff PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-g2-diff PRIVATE tier0n_g2diff tier0n_g2_model tier0n_judge pld_reference)
set_target_properties(tier0n-g2-diff PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
