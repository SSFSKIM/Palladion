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
# The judge for candidates without byte identity (include/tier0n/judge.h, notes/judge.md): distribution against an
# oracle, the registered bleed rule (the reference harness's library), the deep-zoom band, frame hashes, the FD15
# adapter. The FXP oracle is spikes/tier0n/fxp's builder (a target defined after this directory).
find_package(blake3 CONFIG REQUIRED)
pld_library(tier0n_judge SOURCES src/judge.cpp PUBLIC_DEPS tier0n_common tier0n_fxp DEPS pld_reference BLAKE3::blake3)
foreach(t tier0n-judge:judge_main tier0n-fd15-shim:fd15_shim)
  string(REPLACE ":" ";" pair ${t})
  list(GET pair 0 exe)
  list(GET pair 1 src)
  add_executable(${exe} src/${src}.cpp)
  target_compile_options(${exe} PRIVATE -Wall -Wextra)
  target_link_libraries(${exe} PRIVATE tier0n_judge)
  set_target_properties(${exe} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endforeach()
# What the lifted identity rule buys a CPU builder (core-ms a frame): production, FXP, C0+ on one thread.
add_executable(tier0n-judge-cpucost src/cpu_cost.cpp)
target_compile_options(tier0n-judge-cpucost PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-judge-cpucost PRIVATE tier0n_fxp tier0n_cpu pld_perf_pdl)
set_target_properties(tier0n-judge-cpucost PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
