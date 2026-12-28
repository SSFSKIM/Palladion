# cpp/gpu/ — owner C12 N2: the GPU layer (include/palladion/gpu: gpu.h, pass_graph.h, device_class.h), beside
# cpp/rhi and linking nothing of it, with its Metal and Vulkan backends (metal/, vulkan/).
find_package(blake3 CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(zstd CONFIG REQUIRED)  # the kernels' code is packed (packed_module.h)

# Diagnostics (__FILE__ in assertions and checks) name paths relative to the checkout: the repository is public.
set(_pld_gpu_prefix_map "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

# The backends (M2): Vulkan everywhere (KosmicKrisp on macOS), Metal 4 on macOS.
find_package(Vulkan REQUIRED)
set(_pld_gpu_sources src/pass_graph.cpp src/derive.cpp src/lives.cpp src/core.cpp src/export.cpp src/names.cpp src/watchdog.cpp src/packed_module.cpp src/one_entry.cpp
    vulkan/device_vk.cpp)
if(APPLE)
  list(APPEND _pld_gpu_sources metal/device_mtl.mm)
endif()
# What cpp/rhi has of this directory while it is still here: how a Vulkan pipeline is kept from one process to the next.
pld_library(pld_kept_pipeline SOURCES src/kept_pipeline.cpp DEPS pld_cache_file PUBLIC_DEPS Vulkan::Vulkan)
# Its files, which need no Vulkan: the shader compiler's client keeps its answers in such too (cpp/shaderc).
pld_library(pld_cache_file SOURCES src/cache_file.cpp DEPS BLAKE3::blake3 zstd::libzstd_static)
target_compile_options(pld_cache_file PRIVATE ${_pld_gpu_prefix_map})
target_compile_options(pld_kept_pipeline PRIVATE ${_pld_gpu_prefix_map})
pld_library(pld_gpu
  SOURCES ${_pld_gpu_sources}
  DEPS pld_kept_pipeline BLAKE3::blake3 Vulkan::Vulkan zstd::libzstd_static
  PUBLIC_DEPS Threads::Threads)
target_compile_options(pld_gpu PRIVATE ${_pld_gpu_prefix_map})
# Vulkan structures are initialised as {sType} with the rest zeroed.
set_source_files_properties(vulkan/device_vk.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
if(APPLE)
  set_source_files_properties(metal/device_mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(pld_gpu PRIVATE "-framework Metal" "-framework Foundation" "-framework IOSurface")
endif()

# The trace device: every state machine of pld_gpu over a backend that runs nothing. Linked by tests only (this
# directory's and other children's); pld_gpu does not link it.
pld_library(pld_gpu_trace SOURCES trace/trace.cpp trace/sharing.cpp PUBLIC_DEPS pld_gpu)
target_compile_options(pld_gpu_trace PRIVATE ${_pld_gpu_prefix_map})

# The battery's harness (palladion/gpu/testkit.h), linked by GPU tests only: a device of the process's executor under
# validation, the zero-error check, Derived against Oracle, the poison runs, the manifest, the backend's test hooks.
pld_library(pld_gpu_testkit SOURCES testkit/testkit.cpp PUBLIC_DEPS pld_gpu pld_gpu_trace GTest::gtest)
target_compile_options(pld_gpu_testkit PRIVATE ${_pld_gpu_prefix_map})

add_subdirectory(tests)

# What handing a graph over costs on the CPU (the M1 report's measurement); not a test.
add_executable(pld-gpu-handover tools/pld_gpu_handover.cpp)
target_compile_options(pld-gpu-handover PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld-gpu-handover PRIVATE pld_gpu_trace)
set_target_properties(pld-gpu-handover PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# What a driver reads for each pipeline of a kernel; not a test.
add_executable(pld-gpu-entries tools/pld_gpu_entries.cpp)
target_compile_options(pld-gpu-entries PRIVATE -Wall -Wextra ${_pld_gpu_prefix_map})
target_link_libraries(pld-gpu-entries PRIVATE pld_gpu)
set_target_properties(pld-gpu-entries PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
