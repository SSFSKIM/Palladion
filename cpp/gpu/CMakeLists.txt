# cpp/gpu/ — owner C12 N2: the GPU layer (include/palladion/gpu: gpu.h, pass_graph.h, device_class.h), beside
# cpp/rhi and linking nothing of it. Metal and Vulkan backends join in M2 (metal/, vulkan/).
find_package(blake3 CONFIG REQUIRED)
find_package(Threads REQUIRED)

# Diagnostics (__FILE__ in assertions and checks) name paths relative to the checkout: the repository is public.
set(_pld_gpu_prefix_map "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

pld_library(pld_gpu
  SOURCES src/pass_graph.cpp src/derive.cpp src/core.cpp src/names.cpp
  DEPS BLAKE3::blake3
  PUBLIC_DEPS Threads::Threads)
target_compile_options(pld_gpu PRIVATE ${_pld_gpu_prefix_map})

# The trace device: every state machine of pld_gpu over a backend that runs nothing. Linked by tests only (this
# directory's and other children's); pld_gpu does not link it.
pld_library(pld_gpu_trace SOURCES trace/trace.cpp PUBLIC_DEPS pld_gpu)
target_compile_options(pld_gpu_trace PRIVATE ${_pld_gpu_prefix_map})

add_subdirectory(tests)
