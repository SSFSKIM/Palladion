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
# probes: the fine kernel with one part left out each (tier0n-g2 probe), to find a construct a driver refuses
set(_g2_probe_libs "")
foreach(c 1 2 6)
  tier0n_kernels(tier0n_g2_probe${c} SOURCES shaders/g2_fine.slang
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/spikes/tier0n/gpu/src"
    DEFINES G2_CUT=${c} SUFFIX _c${c})
  list(APPEND _g2_probe_libs tier0n_g2_probe${c})
endforeach()
pld_library(tier0n_g2 SOURCES src/g2.cpp DEPS tier0n_g2_kernels ${_g2_probe_libs} PUBLIC_DEPS tier0n_gpu pld_render_tier0)
target_include_directories(tier0n_g2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
add_executable(tier0n-g2 src/main.cpp)
target_compile_options(tier0n-g2 PRIVATE -Wall -Wextra)
target_link_libraries(tier0n-g2 PRIVATE tier0n_g2 tier0n_g2_model tier0n_judge)
set_target_properties(tier0n-g2 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
