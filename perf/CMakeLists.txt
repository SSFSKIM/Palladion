# perf/ — owner K9 (C1 FD2), except perf/tools/pdl (K5) and perf/tools/w3d (K6),
# which the top-level build adds itself. A stub from K0.
add_custom_target(pld_perf)

# The frame cache's cost per frame (K9.c): pld-cache-cost, a timed tool run by hand or under a
# machine's measurement lock; it renders in process with its own epoch and cache root.
add_executable(pld-cache-cost tools/cache/pld_cache_cost.cpp)
target_compile_options(pld-cache-cost PRIVATE -Wall -Wextra)
target_link_libraries(pld-cache-cost PRIVATE pld_render_delegate pld_daemon_core)  # its own build id
set_target_properties(pld-cache-cost PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Optional offline C11 audit; no renderer or reference library depends on it.
add_executable(pld-picture-pairs EXCLUDE_FROM_ALL c11/picture_pairs.cpp)
target_compile_options(pld-picture-pairs PRIVATE -Wall -Wextra)
target_link_libraries(pld-picture-pairs PRIVATE pld_eval pld_daemon_overlay_pdl pld_reference pld_render_tier0_overlay)
set_target_properties(pld-picture-pairs PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-chunk-ranges EXCLUDE_FROM_ALL c11/chunk_ranges.cpp)
target_compile_options(pld-chunk-ranges PRIVATE -Wall -Wextra)
target_link_libraries(pld-chunk-ranges PRIVATE pld_media_chunks)
set_target_properties(pld-chunk-ranges PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-both-passes EXCLUDE_FROM_ALL c11/both_passes.cpp)
target_compile_options(pld-both-passes PRIVATE -Wall -Wextra)
target_link_libraries(pld-both-passes PRIVATE pld_coverage2d_cpu pld_render_tier0_overlay)
set_target_properties(pld-both-passes PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What each stage of a 3D scene's frame costs in the frame loop (workloads/debris). driver_memory.cpp stands in front of two
# entry points of the Vulkan loader.
find_package(Vulkan REQUIRED)
add_executable(pld-frame-stages EXCLUDE_FROM_ALL workloads/debris/stages.cpp "${CMAKE_SOURCE_DIR}/cpp/render/source/tests/driver_memory.cpp")
target_link_libraries(pld-frame-stages PRIVATE pld_package_source pld_exprnodes pld_loop_engine pld_loop_outputs pld_loop_fused_outputs
  pld_loop_sinks pld_coverage2d_node pld_view3d pld_gpu_trace Vulkan::Vulkan ${CMAKE_DL_LIBS})
target_compile_options(pld-frame-stages PRIVATE -Wall -Wextra)
set_target_properties(pld-frame-stages PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin" ENABLE_EXPORTS ON)
# The edges study (spikes/3d-edges): it reads what a view's raster draws and uses nothing of the engine.
find_package(OpenColorIO CONFIG REQUIRED)
add_executable(pld-edges EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/spikes/3d-edges/edges.cpp")
target_link_libraries(pld-edges PRIVATE OpenColorIO::OpenColorIO)
target_compile_options(pld-edges PRIVATE -Wall -Wextra -O3 -march=x86-64-v4)
set_target_properties(pld-edges PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-edges-gpu EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/spikes/3d-edges/gpu/bench.cpp")
target_link_libraries(pld-edges-gpu PRIVATE Vulkan::Vulkan)
target_compile_options(pld-edges-gpu PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(pld-edges-gpu PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
