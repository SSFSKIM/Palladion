# spikes/tier0n/g2/ — G2: a GPU-shaped Tier 0 for the round with byte identity lifted (notes/g2.md). The CPU model of
# its exact function (src/model.h) is the oracle its kernels must equal byte for byte.
pld_library(tier0n_g2_model SOURCES src/model.cpp PUBLIC_DEPS pld_render_tier0 tier0n_judge)
target_include_directories(tier0n_g2_model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
add_executable(tier0n-g2-model src/model_main.cpp)
target_compile_options(tier0n-g2-model PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-g2-model PRIVATE tier0n_g2_model tier0n_judge)
set_target_properties(tier0n-g2-model PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# the kernels (Vulkan SPIR-V; on macOS also MSL) and the GPU driver
tier0n_kernels(tier0n_g2_kernels
  SOURCES shaders/g2_geom.slang shaders/g2_fine.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
  METAL)
# the fine kernel with cycle counters (SPIR-V only: Metal has no shader clock), for `tier0n-g2 profile`
tier0n_kernels(tier0n_g2_prof SOURCES shaders/g2_fine.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
  DEFINES G2_PROFILE=1 SUFFIX _prof)
# the fine kernel in about half the threadgroup memory (`--fine lite`; the same function, 128 entries a tile)
tier0n_kernels(tier0n_g2_lite SOURCES shaders/g2_fine.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
  DEFINES G2_LITE=1 SUFFIX _lite METAL)
# G2_FLOAT: the float32 measurement variant (not G2's function; `--float`), both passes, fast math on Metal
tier0n_kernels(tier0n_g2_float SOURCES shaders/g2_geom.slang shaders/g2_fine.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
  DEFINES G2_FLOAT=1 SUFFIX _float METAL FASTMATH)
# G2_FASTDIV: G2's function bit for bit without the software 64-bit division (`--fastdiv`; safe math on Metal)
tier0n_kernels(tier0n_g2_fastdiv SOURCES shaders/g2_geom.slang shaders/g2_fine.slang
  INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
  DEFINES G2_FASTDIV=1 SUFFIX _fastdiv METAL)
pld_library(tier0n_g2 SOURCES src/g2.cpp DEPS tier0n_g2_kernels tier0n_g2_prof tier0n_g2_lite tier0n_g2_float tier0n_g2_fastdiv tier0n_judge PUBLIC_DEPS tier0n_gpu pld_render_tier0)
# exact.slang's div_rn_fast against div_rn, in C++ (G2_FASTDIV's proof)
add_executable(tier0n-fastdiv-check tools/fastdiv_check.cpp)
set_target_properties(tier0n-fastdiv-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
target_include_directories(tier0n_g2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
add_executable(tier0n-g2 src/main.cpp)
target_compile_options(tier0n-g2 PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-g2 PRIVATE tier0n_g2 tier0n_g2_model tier0n_judge)
set_target_properties(tier0n-g2 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
