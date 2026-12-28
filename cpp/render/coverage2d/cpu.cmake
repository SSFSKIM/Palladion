# The strokes' outlines, for both executors and the checks.
pld_library(pld_coverage2d_outline SOURCES src/outline.cpp PUBLIC_DEPS pld_curve pld_scene)
pld_library(pld_coverage2d_cpu SOURCES src/cpu.cpp src/fold.cpp src/cpu_flat.cpp src/cpu_lanes.cpp src/streams.cpp src/soft.cpp src/field.cpp src/form.cpp src/edge.cpp src/layer_view.cpp src/layer_stack.cpp src/plane_draw.cpp
  PUBLIC_DEPS pld_coverage2d pld_coverage2d_outline pld_scene)
# The overlay node's CPU half: a frame's steps, drawn once each, as streams.
pld_library(pld_coverage2d_frame SOURCES src/frame_data.cpp src/resident_pictures.cpp src/drawn_layers.cpp src/drawn_soft.cpp PUBLIC_DEPS pld_coverage2d_cpu pld_coverage2d_bin pld_render_context pld_loop_residency)
pld_test(pld_coverage2d_cpu_test SOURCES tests/cpu_test.cpp tests/cpu_groups_test.cpp tests/soft_test.cpp tests/layers_test.cpp tests/image_test.cpp tests/rest_test.cpp tests/form_test.cpp tests/edge_test.cpp tests/outline_test.cpp tests/streams_test.cpp tests/frame_data_test.cpp tests/plane_draw_test.cpp
  DEPS pld_coverage2d_frame pld_motion_composite)
# Layers in the world drawn plainly, for whoever judges the passes that draw them.
pld_library(pld_coverage2d_world_reference SOURCES testing/world_reference.cpp PUBLIC_DEPS pld_coverage2d_cpu)
target_include_directories(pld_coverage2d_world_reference PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testing")
pld_test(pld_coverage2d_world_reference_test SOURCES tests/world_reference_test.cpp tests/package_world_test.cpp
  DEPS pld_coverage2d_world_reference pld_ir_build)
target_include_directories(pld_coverage2d_world_reference_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/eval/src")
# Groups from a package's nodes to pixels, with the evaluator tests' kit.
pld_test(pld_coverage2d_package_test SOURCES tests/package_groups_test.cpp DEPS pld_coverage2d_cpu pld_scene pld_ir_build)
target_include_directories(pld_coverage2d_package_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_SOURCE_DIR}/cpp/eval/src")
# The node: engine.overlay2d's group coverage2d.
pld_library(pld_coverage2d_node SOURCES src/node.cpp src/front.cpp src/front_cost.cpp src/stack.cpp src/layer.cpp src/drawn_cards.cpp src/frame_parts.cpp src/node_cost.cpp src/moving.cpp DEPS pld_coverage2d_shaders pld_coverage2d_bin_shaders
  PUBLIC_DEPS pld_coverage2d_frame pld_graph pld_gpu pld_motion_composite)
set(PLD_OVERLAY2D_PRODUCTION ${PLD_OVERLAY2D_PRODUCTION} pld_coverage2d_node CACHE INTERNAL "")
pld_test(pld_coverage2d_node_test SOURCES tests/node_test.cpp
  DEPS pld_coverage2d_node pld_coverage2d_control_shaders pld_overlay2d pld_gpu_trace pld_gpu_testkit)
# On a GPU, through run_battery.sh.
add_executable(pld-n5-compose tests/compose_gpu_test.cpp)
target_compile_options(pld-n5-compose PRIVATE -Wall -Wextra "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
target_link_libraries(pld-n5-compose PRIVATE pld_coverage2d_node pld_coverage2d_control_shaders pld_overlay2d
  pld_overlay2d_control_shaders pld_gpu_testkit pld_gpu_test_guard pld_perf_pdl pld_scene pld_ir_build GTest::gtest_main)
set_target_properties(pld-n5-compose PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# A whole shutter by one node, held against hundreds of moments of the CPU's.
add_executable(pld_coverage2d_moving_gpu_test tests/moving_gpu_test.cpp)
target_link_libraries(pld_coverage2d_moving_gpu_test PRIVATE pld_coverage2d_node pld_coverage2d_control_shaders pld_overlay2d
  pld_gpu_testkit pld_gpu_test_guard pld_scene GTest::gtest_main)
set_target_properties(pld_coverage2d_moving_gpu_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Its GPU time, on demand.
add_executable(pld-n5-compose-times tests/compose_times.cpp)
target_link_libraries(pld-n5-compose-times PRIVATE pld_coverage2d_node pld_coverage2d_control_shaders pld_overlay2d pld_gpu_testkit pld_perf_pdl pld_scene pld_ir_build GTest::gtest)
set_target_properties(pld-n5-compose-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Kept layers made on the GPU, against the CPU's.
add_executable(pld-n5-layer-make tests/layer_make.cpp)
target_link_libraries(pld-n5-layer-make PRIVATE pld_coverage2d_node pld_gpu_testkit pld_scene pld_ir_build GTest::gtest)
set_target_properties(pld-n5-layer-make PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What a film's kept parts hold, against what the host takes them to need.
add_executable(pld-n5-layer-holds tests/layer_holds.cpp)
target_link_libraries(pld-n5-layer-holds PRIVATE pld_coverage2d_node pld_scene)
set_target_properties(pld-n5-layer-holds PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# The layers that change, by one node (engine.layers2d), timed.
add_executable(pld-n5-layers-times tests/layers_times.cpp)
target_link_libraries(pld-n5-layers-times PRIVATE pld_coverage2d_node pld_coverage2d_control_shaders pld_overlay2d pld_gpu_testkit pld_scene pld_ir_build GTest::gtest)
set_target_properties(pld-n5-layers-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Whole frames that read kept layers, as a render has them: against the CPU's, against one drawn alone, and timed.
add_executable(pld-n5-layer-frames tests/layer_frames.cpp)
target_link_libraries(pld-n5-layer-frames PRIVATE pld_coverage2d_node pld_coverage2d_control_shaders pld_overlay2d pld_gpu_testkit pld_scene pld_ir_build GTest::gtest)
set_target_properties(pld-n5-layer-frames PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-n5-pixel-counts tests/pixel_counts.cpp)
target_link_libraries(pld-n5-pixel-counts PRIVATE pld_coverage2d_cpu pld_scene pld_ir_build)
set_target_properties(pld-n5-pixel-counts PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-n5-cpu-check tests/cpu_check.cpp)
target_link_libraries(pld-n5-cpu-check PRIVATE pld_coverage2d_cpu pld_perf_pdl)
set_target_properties(pld-n5-cpu-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-n5-cpu-pairs tests/cpu_pairs.cpp)
target_link_libraries(pld-n5-cpu-pairs PRIVATE pld_coverage2d_cpu)
set_target_properties(pld-n5-cpu-pairs PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-n5-reuse tests/reuse_scenes.cpp)
target_link_libraries(pld-n5-reuse PRIVATE pld_coverage2d_bin)
set_target_properties(pld-n5-reuse PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-n5-supply tests/supply.cpp)
target_link_libraries(pld-n5-supply PRIVATE pld_coverage2d_cpu)
set_target_properties(pld-n5-supply PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What blurred pictures cost the CPU, on the study's files.
add_executable(pld-soft-times tests/soft_times.cpp)
target_link_libraries(pld-soft-times PRIVATE pld_coverage2d_cpu)
set_target_properties(pld-soft-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
include(tests/cpu_bench.cmake)
add_executable(pld-soft-film-times tests/soft_film_times.cpp)
target_link_libraries(pld-soft-film-times PRIVATE pld_coverage2d_frame)
set_target_properties(pld-soft-film-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Which member draws each of a set of illustrations.
add_executable(pld-n5-illustrations tests/illustrations.cpp)
target_link_libraries(pld-n5-illustrations PRIVATE pld_coverage2d_bin)
set_target_properties(pld-n5-illustrations PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# The resvg suite's gradients against resvg: tests/svg/run.sh.
add_executable(pld-n5-svg tests/svg/svg.cpp)
target_link_libraries(pld-n5-svg PRIVATE pld_coverage2d_cpu)
set_target_properties(pld-n5-svg PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# A package's first frame on the CPU: what the SVG import writes against a browser's picture.
add_executable(pld-n5-package tests/svg/package.cpp)
target_link_libraries(pld-n5-package PRIVATE pld_coverage2d_cpu pld_scene pld_ir_build)
set_target_properties(pld-n5-package PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What the CPU executor takes for a frame of a package, by its phases.
add_executable(pld-n5-cpu-times tests/cpu_times.cpp)
target_link_libraries(pld-n5-cpu-times PRIVATE pld_coverage2d_cpu pld_scene pld_ir_build)
set_target_properties(pld-n5-cpu-times PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# Light between a lamp's places against palladion.rig.light's own sum: tests/field_film.py.
add_executable(pld-n5-field-film tests/field_film.cpp)
target_link_libraries(pld-n5-field-film PRIVATE pld_coverage2d_cpu)
# Figures lit from their forms, drawn from a file.
add_executable(pld-n5-form-film tests/form_film.cpp)
target_link_libraries(pld-n5-form-film PRIVATE pld_coverage2d_cpu)
set_target_properties(pld-n5-field-film pld-n5-form-film PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
