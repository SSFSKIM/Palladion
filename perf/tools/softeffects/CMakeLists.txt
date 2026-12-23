# perf/tools/softeffects/ — a study: blurs kept on a coarse grid of the object's own, against an ideal Gaussian. CPU only.
# On demand; no renderer depends on it.
add_executable(pld-soft-effects EXCLUDE_FROM_ALL soft_effects.cpp)
target_compile_options(pld-soft-effects PRIVATE -Wall -Wextra -O3 -march=native -fno-math-errno -fno-trapping-math)
target_link_libraries(pld-soft-effects PRIVATE pld_coverage2d)
set_target_properties(pld-soft-effects PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
