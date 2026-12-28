# Layers in the world (C4): what a frame reads of them, and the nodes that lay them down.
find_package(zstd CONFIG REQUIRED)  # the planes' test keeps its exact pictures packed
pld_library(pld_world2d_frame SOURCES src/world.cpp src/planes.cpp PUBLIC_DEPS pld_coverage2d_frame pld_graph pld_scene)
pld_library(pld_world2d SOURCES src/node.cpp src/lens.cpp src/planes_node.cpp DEPS pld_world2d_shaders PUBLIC_DEPS pld_world2d_frame pld_coverage2d_node pld_graph pld_gpu pld_render_context)
set(_world2d_gpu pld_world2d pld_coverage2d_world_reference pld_motion_composite pld_loop_outputs pld_loop_residency pld_gpu_testkit pld_scene pld_ir_build)
pld_test(pld_world2d_frame_test SOURCES tests/world_test.cpp DEPS ${_world2d_gpu})
pld_test(pld_world2d_gpu_test SOURCES tests/world_gpu_test.cpp DEPS ${_world2d_gpu} LABELS gpu)
pld_test(pld_world2d_planes_gpu_test SOURCES tests/planes_gpu_test.cpp DEPS ${_world2d_gpu} pld_scene_key_contract pld_reference_paint_scene zstd::libzstd_static LABELS gpu)
target_compile_definitions(pld_world2d_planes_gpu_test PRIVATE PLD_PLANES_EXACT="${CMAKE_CURRENT_SOURCE_DIR}/tests/planes_exact")
pld_scene_kit(pld_world2d_planes_gpu_test)
target_include_directories(pld_world2d_planes_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/scene/src")
if(APPLE)  # Metal reads its validation switches when the process starts
  # The front passes that make the pictures fit with API validation but not with shader instrumentation (bin_gpu_test.cpp).
  set_tests_properties(pld_world2d_gpu_test pld_world2d_planes_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
endif()
# Drawings and clips on a GPU, against sums by hand and the reference: their pictures and their times.
add_executable(pld-world2d tests/world_frames.cpp)
target_compile_options(pld-world2d PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-world2d PRIVATE ${_world2d_gpu})
set_target_properties(pld-world2d PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-world2d-planes tests/planes_times.cpp)
target_compile_options(pld-world2d-planes PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-world2d-planes PRIVATE ${_world2d_gpu} pld_scene_key_contract pld_reference_paint_scene)
pld_scene_kit(pld-world2d-planes)
target_include_directories(pld-world2d-planes PRIVATE "${CMAKE_SOURCE_DIR}/cpp/scene/src")
set_target_properties(pld-world2d-planes PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-world2d-film tests/planes_film.cpp)
target_compile_options(pld-world2d-film PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-world2d-film PRIVATE ${_world2d_gpu} pld_media_pictures pld_scene_key_contract pld_reference_paint_scene)
pld_scene_kit(pld-world2d-film)
target_include_directories(pld-world2d-film PRIVATE "${CMAKE_SOURCE_DIR}/cpp/scene/src")
set_target_properties(pld-world2d-film PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
