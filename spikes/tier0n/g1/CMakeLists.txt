# spikes/tier0n/g1/ — G1: production's strip builder as GPU compute kernels (the same function, bit for bit).
tier0n_kernels(tier0n_g1_kernels
  SOURCES shaders/g1_util.slang shaders/g1_flatten.slang shaders/g1_rows.slang shaders/g1_sweep.slang
          shaders/g1_assemble.slang shaders/g1_v1_flatten.slang shaders/g1_v1_rows.slang shaders/g1_v1_sweep.slang
          shaders/g1_v1_assemble.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src")
# the same kernels under FXP's rule (G1_FXP=1: no binary64; the only form Metal runs), and the grid stage it adds;
# on macOS also as MSL (tier0n_kernels' METAL)
tier0n_kernels(tier0n_g1_fxp_kernels
  SOURCES shaders/g1_util.slang shaders/g1_flatten.slang shaders/g1_rows.slang shaders/g1_sweep.slang
          shaders/g1_assemble.slang shaders/g1_fxp.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
  DEFINES G1_FXP=1
  SUFFIX _fxp
  METAL)
pld_library(tier0n_g1 SOURCES src/g1.cpp DEPS tier0n_g1_kernels tier0n_g1_fxp_kernels PUBLIC_DEPS tier0n_gpu tier0n_common)
target_include_directories(tier0n_g1 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
add_executable(tier0n-g1 src/main.cpp)
target_link_libraries(tier0n-g1 PRIVATE tier0n_g1 tier0n_fxp)
set_target_properties(tier0n-g1 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
