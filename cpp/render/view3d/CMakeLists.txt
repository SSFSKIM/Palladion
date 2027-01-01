# CPU preparation, device residency and recording are separate ownership boundaries.
pld_library(pld_view3d_mesh SOURCES src/mesh.cpp PUBLIC_DEPS pld_loop_residency pld_regions pld_shapes_coarser DEPS pld_eval)
pld_test(pld_view3d_mesh_test SOURCES tests/mesh_test.cpp DEPS pld_view3d_mesh pld_gpu_trace)

pld_library(pld_view3d_prepare SOURCES src/prepare.cpp src/mark_tree.cpp src/air.cpp src/sent_places.cpp src/plane_place.cpp src/card.cpp ../tier1/src/slug.cpp
  PUBLIC_DEPS pld_scene pld_eval pld_exprnodes_layout pld_shapes_layout pld_regions)
target_include_directories(pld_view3d_prepare PRIVATE ../tier1/src)
pld_test(pld_view3d_prepare_test SOURCES tests/prepare_test.cpp tests/mark_tree_test.cpp DEPS pld_view3d_prepare pld_perf_w3d)
pld_test(pld_view3d_plane_place_test SOURCES tests/plane_place_test.cpp DEPS pld_view3d_prepare)

pld_library(pld_view3d SOURCES src/view.cpp src/tile.cpp src/edge_step.cpp src/shutter.cpp src/shutter_motion.cpp src/shutter_glass.cpp src/shutter_lookup.cpp src/tile_sort.cpp src/codes_step.cpp src/moment_step.cpp src/surfaces.cpp src/formula_hits.cpp src/lit.cpp src/sheet_light.cpp src/sent_grid.cpp src/images_step.cpp src/takes.cpp src/copies.cpp src/rungs.cpp src/lines.cpp src/lines_tiles.cpp src/lines_halo.cpp src/solids.cpp src/air_over.cpp src/bodies.cpp src/cloud_shade.cpp src/card_pictures.cpp src/card_order.cpp PUBLIC_DEPS pld_motion_composite pld_view3d_prepare pld_view3d_mesh pld_coverage2d_node pld_exprnodes
  DEPS pld_view3d_shaders pld_view3d_formula_shaders pld_view3d_exact_shaders pld_view3d_edge_shaders pld_shutter_shaders pld_light pld_render_pictures pld_render_map pld_loop_outputs pld_rows pld_shapes)
pld_test(pld_view3d_record_test SOURCES tests/record_test.cpp DEPS pld_view3d pld_perf_w3d pld_gpu_trace)

# A coat, a sheen and a gloss drawn out over lit surfaces (layers.h).
pld_library(pld_view3d_layers SOURCES src/layers_step.cpp PUBLIC_DEPS pld_view3d DEPS pld_view3d_shaders pld_view3d_layers_shaders pld_mirror_shaders pld_mirror_layers_shaders)
# What bloom and halation start from in a frame with 3D (glow.h).
pld_library(pld_view3d_glow SOURCES src/glow.cpp PUBLIC_DEPS pld_view3d pld_loop_finish DEPS pld_loop_light_shaders)
# A frame's light before a look, for who measures it (meter.h).
pld_library(pld_view3d_meter SOURCES src/meter.cpp PUBLIC_DEPS pld_view3d DEPS pld_loop_meter_shaders pld_view3d_shaders)

# A Mac's plain light: a view drawn, composed and coded in one pass (plain.h).
pld_library(pld_view3d_plain SOURCES src/plain.cpp src/sun_step.cpp PUBLIC_DEPS pld_view3d pld_loop_fused_outputs DEPS pld_loop_finish pld_view3d_plain_shaders)

# A one-step frame of an opaque view, composed and coded from its raster (raster_outputs.h). On the trace device, which
# frames take it; on a GPU, its bytes against those of the passes it replaces, for every output kind.
pld_library(pld_view3d_raster_outputs SOURCES src/raster_outputs.cpp PUBLIC_DEPS pld_view3d pld_loop_fused_outputs
  DEPS pld_view3d_shaders pld_view3d_fused_shaders)
set(_raster_deps pld_rows pld_view3d_raster_outputs pld_loop_outputs pld_loop_output_reference pld_loop_check_shaders
  pld_motion_composite pld_exprnodes pld_shapes pld_render_pictures pld_gpu_testkit pld_gpu_trace)
pld_test(pld_view3d_raster_test SOURCES tests/raster_test.cpp DEPS ${_raster_deps})
pld_test(pld_view3d_raster_gpu_test SOURCES tests/raster_gpu_test.cpp DEPS ${_raster_deps} pld_graph_reuse_check pld_view3d_shaders LABELS gpu)
# A moving shutter from two views (shutter.h): which frames take it, and its picture.
pld_test(pld_view3d_shutter_test SOURCES tests/shutter_test.cpp DEPS ${_raster_deps} pld_shutter_shaders)
pld_test(pld_view3d_shutter_gpu_test SOURCES tests/shutter_gpu_test.cpp tests/shape_gpu_test.cpp DEPS ${_raster_deps} pld_closedform pld_gpu_battery_shaders LABELS gpu)
# The glow of 3D (glow.h) of frames that move, against the mean of many moments.
pld_test(pld_view3d_glow_gpu_test SOURCES tests/glow_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_glow LABELS gpu)
# What the two views keep of their transparent surfaces and cards, against the same composed on the CPU.
pld_test(pld_view3d_glass_gpu_test SOURCES tests/glass_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_control_shaders LABELS gpu)
# Where a pixel's point of a surface that changes its shape is at the shutter's ends (way_of.slang), against shape.slang's raster.
pld_test(pld_view3d_way_of_gpu_test SOURCES tests/way_of_gpu_test.cpp DEPS pld_view3d pld_view3d_control_shaders pld_gpu_testkit LABELS gpu)
# What the air is along a line through an open lens (air.slang), against a camera that stands in that point of the lens.
pld_test(pld_view3d_air_line_gpu_test SOURCES tests/air_line_gpu_test.cpp DEPS pld_view3d_prepare pld_view3d_control_shaders pld_gpu_testkit LABELS gpu)
# Light that comes to a place, found, kept and read (arrived.slang).
pld_test(pld_view3d_arrived_gpu_test SOURCES tests/arrived_gpu_test.cpp DEPS pld_view3d pld_view3d_control_shaders pld_gpu_testkit LABELS gpu)
# What a view's readers get of its pixels' surfaces (surfaces.h), against the scene's triangles.
pld_test(pld_view3d_surfaces_gpu_test SOURCES tests/surfaces_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_control_shaders LABELS gpu)
# What a formula answers at a place, by the interpreter and by its own instructions, and where a line meets it.
pld_test(pld_view3d_formula_hits_gpu_test SOURCES tests/formula_hits_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_place_check_shaders pld_eval_testing LABELS gpu)
target_include_directories(pld_view3d_formula_hits_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/exprnodes/tests")
target_compile_definitions(pld_view3d_formula_hits_gpu_test PRIVATE "PLD_SPIRV_VAL=\"${PLD_SPIRV_VAL}\"")
# The view shaded from them, by known shares of the lamps' light (lit.h).
pld_test(pld_view3d_lit_gpu_test SOURCES tests/lit_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_layers pld_view3d_control_shaders LABELS gpu)
# In which order they lie over one another where they stand on, go through and ring one another.
pld_test(pld_view3d_card_order_test SOURCES tests/card_order_test.cpp DEPS pld_view3d)
# Cards read as pictures (card_pictures.h), against the same drawn from their paths and against a frame of many more pixels.
pld_test(pld_view3d_cards_gpu_test SOURCES tests/cards_gpu_test.cpp DEPS ${_raster_deps} LABELS gpu)
# Every paint, blend and group on a card, against the same drawing flat.
pld_test(pld_view3d_painted_gpu_test SOURCES tests/painted_gpu_test.cpp DEPS ${_raster_deps} pld_coverage2d_node LABELS gpu)
# Edges by the area of each surface, through the frame loop.
pld_test(pld_view3d_edges_gpu_test SOURCES tests/edges_gpu_test.cpp DEPS pld_render_sky pld_render_shadows pld_sky_check_shaders pld_package_source pld_loop_engine
  pld_loop_outputs pld_loop_fused_outputs pld_loop_sinks pld_view3d_raster_outputs pld_view3d pld_ir_build pld_eval pld_gpu_testkit LABELS gpu)
target_include_directories(pld_view3d_edges_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
set_tests_properties(pld_view3d_edges_gpu_test PROPERTIES TIMEOUT 1800)
# Light and mist in the air, against small steps on the processor.
pld_test(pld_view3d_air_gpu_test SOURCES tests/air_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_glow LABELS gpu)
# And over a frame whose shutter is open, against a long exposure.
pld_test(pld_view3d_air_shutter_gpu_test SOURCES tests/air_shutter_gpu_test.cpp DEPS ${_raster_deps} pld_ir_build pld_eval_testing LABELS gpu)
target_include_directories(pld_view3d_air_shutter_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
# Images on surfaces, by every path that shades one.
pld_test(pld_view3d_images_gpu_test SOURCES tests/images_gpu_test.cpp DEPS ${_raster_deps} LABELS gpu)
# What lies painted on them.
pld_test(pld_view3d_marks_gpu_test SOURCES tests/marks_gpu_test.cpp DEPS ${_raster_deps} pld_view3d_layers LABELS gpu)
# Solids cut open, against the same cut beforehand.
pld_test(pld_view3d_cuts_gpu_test SOURCES tests/cuts_gpu_test.cpp DEPS ${_raster_deps} pld_cuts LABELS gpu)
# Meshes whose points are data over time, against the same as plain ones, by the same paths.
pld_test(pld_view3d_shapes_gpu_test SOURCES tests/shapes_gpu_test.cpp DEPS ${_raster_deps} LABELS gpu)
target_include_directories(pld_view3d_shapes_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/shapes/tests")
# Which copies a view lists (copies.h), against the rows' own values.
pld_test(pld_view3d_copies_gpu_test SOURCES tests/copies_gpu_test.cpp DEPS ${_raster_deps} pld_rows pld_ir_build pld_eval_testing LABELS gpu)
target_include_directories(pld_view3d_copies_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
foreach(test pld_view3d_glow_gpu_test pld_view3d_shapes_gpu_test pld_view3d_copies_gpu_test pld_view3d_cuts_gpu_test pld_view3d_cards_gpu_test pld_view3d_painted_gpu_test pld_view3d_air_gpu_test pld_view3d_air_shutter_gpu_test pld_view3d_images_gpu_test pld_view3d_marks_gpu_test pld_view3d_lit_gpu_test pld_view3d_surfaces_gpu_test pld_view3d_raster_test pld_view3d_raster_gpu_test pld_view3d_shutter_test pld_view3d_shutter_gpu_test pld_view3d_glass_gpu_test)
  target_include_directories(${test} PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/loop/tests")
endforeach()
# A program that finds none of its kernels compiled by the driver spends about 350 s on that before its first picture. Those that make the
# most pipelines need far longer where the validation layer is on and others use the machine: a first test alone took 801 s on an L4.
set_tests_properties(pld_view3d_raster_gpu_test pld_view3d_glow_gpu_test pld_view3d_glass_gpu_test pld_view3d_surfaces_gpu_test
  pld_view3d_cards_gpu_test pld_view3d_painted_gpu_test pld_view3d_air_gpu_test pld_view3d_copies_gpu_test pld_view3d_cuts_gpu_test pld_view3d_shapes_gpu_test pld_view3d_marks_gpu_test PROPERTIES TIMEOUT 1800)
set_tests_properties(pld_view3d_shutter_gpu_test pld_view3d_lit_gpu_test pld_view3d_images_gpu_test pld_view3d_air_shutter_gpu_test PROPERTIES TIMEOUT 5400)
# The same with no GPU, for what the layer refuses to push.
foreach(suite shutter glow glass surfaces lit cards painted edges images cuts copies shapes raster air air_shutter)
  pld_pushes_test(pld_view3d_${suite})
endforeach()
if(APPLE)  # Metal reads its validation switches when the process starts
  add_test(NAME pld_view3d_tile_rate_test COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/tile_rate.py"
    "${CMAKE_BINARY_DIR}/shaders/view3d/pld_view3d_shaders/view_tile_draw.metal"
    "${CMAKE_BINARY_DIR}/shaders/view3d/pld_view3d_shaders/view_tile_draw_images.metal"
    "${CMAKE_BINARY_DIR}/shaders/view3d/pld_view3d_shaders/view_tile_draw_lamps.metal"
    "${CMAKE_BINARY_DIR}/shaders/view3d/pld_view3d_plain_shaders/view_plain.metal"
    "${CMAKE_BINARY_DIR}/shaders/view3d/pld_view3d_plain_shaders/view_plain_images.metal"
    "${CMAKE_BINARY_DIR}/shaders/view3d/pld_view3d_plain_shaders/view_plain_lamps.metal")
  set_tests_properties(pld_view3d_tile_rate_test PROPERTIES LABELS gpu)
  set_tests_properties(pld_view3d_raster_gpu_test pld_view3d_shutter_gpu_test pld_view3d_glow_gpu_test pld_view3d_glass_gpu_test pld_view3d_surfaces_gpu_test
    pld_view3d_images_gpu_test pld_view3d_marks_gpu_test pld_view3d_shapes_gpu_test pld_view3d_copies_gpu_test pld_view3d_cuts_gpu_test pld_view3d_air_shutter_gpu_test pld_view3d_way_of_gpu_test pld_view3d_arrived_gpu_test pld_view3d_air_line_gpu_test pld_view3d_edges_gpu_test pld_view3d_formula_hits_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1;MTL_DEBUG_LAYER_ERROR_MODE=assert")
  # Shader instrumentation doubles the front passes’, csTail’s and the clouds’ threadgroup memory past the device limit (bin_gpu_test.cpp).
  set_tests_properties(pld_view3d_cards_gpu_test pld_view3d_painted_gpu_test pld_view3d_lit_gpu_test pld_view3d_air_gpu_test PROPERTIES ENVIRONMENT
    "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=0;MTL_DEBUG_LAYER_ERROR_MODE=assert;PALLADION_GPU_API_VALIDATION_ONLY=1")
endif()

# The views through the graph, against themselves drawn in other ways and against closed forms (ci/jobs.d/n4-view3d*.toml).
add_executable(pld-view3d-pixels tests/pixels.cpp)
target_link_libraries(pld-view3d-pixels PRIVATE pld_view3d pld_view3d_control_shaders pld_view3d_control_exact_shaders pld_gpu_testkit
  pld_gpu_trace pld_perf_w3d GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-view3d-pixels PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-coarser tests/coarser_main.cpp)
target_link_libraries(pld-coarser PRIVATE pld_view3d)
set_target_properties(pld-coarser PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-view3d-foldgroup tests/fold_group.cpp)
target_link_libraries(pld-view3d-foldgroup PRIVATE pld_view3d pld_view3d_control_shaders pld_view3d_control_exact_shaders pld_regions_check_shaders
  pld_gpu_testkit pld_gpu_trace pld_perf_w3d GTest::gtest_main pld_gpu_test_guard)
set_target_properties(pld-view3d-foldgroup PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME pld_view3d_foldgroup_trace_test COMMAND pld-view3d-foldgroup
  "--gtest_filter=FoldGroupTrace.*" --gtest_fail_if_no_test_selected)
add_test(NAME pld_view3d_check_script_test COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_test.sh")
add_test(NAME pld_view3d_trace_test COMMAND pld-view3d-pixels
  "--gtest_filter=ViewControlTrace.*" --gtest_fail_if_no_test_selected)

# The sorted tiles of a blurred frame, by the text of their kernels.
pld_test(pld_view3d_tile_class_test SOURCES tests/tile_class_test.cpp DEPS pld_view3d)
target_include_directories(pld_view3d_tile_class_test PRIVATE "${CMAKE_SOURCE_DIR}/shaders/regions" "${CMAKE_SOURCE_DIR}/shaders/common")
pld_test(pld_view3d_tail_test SOURCES tests/tail_test.cpp)
target_include_directories(pld_view3d_tail_test PRIVATE "${CMAKE_SOURCE_DIR}/shaders/view3d")
