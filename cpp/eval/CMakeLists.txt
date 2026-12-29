# cpp/eval/ — owner K1 (C1 FD2): ExprIR's operation table and CPU evaluators (value,
# derivative, interval, f32 bound), the plot-break helper, and what the build stages
# run: binding-time validation, Flicks and the frame grid, the timing solve, track
# resolution and stateful bakes (FD3, FD4, FD6, FD11); scene evaluation and FrameSnapshot (K1.d).
# How deep a place lies in a body of triangles: geometry alone, which the SDK's compiled part has too (cpp/pywire).
pld_library(pld_eval_depth SOURCES src/depth.cpp src/forms.cpp src/ground.cpp)
find_package(Threads REQUIRED)
target_link_libraries(pld_eval_depth PUBLIC Threads::Threads)
pld_test(pld_eval_depth_test SOURCES tests/depth_test.cpp tests/noise_skin_test.cpp tests/ground_test.cpp DEPS pld_eval_depth)
pld_library(pld_eval
  SOURCES src/expr_ops.cpp src/expr_graph.cpp src/expr_program.cpp src/expr_line.cpp src/expr_line_f32.cpp src/expr_jets.cpp
          src/line_lanes.cpp src/line_table.cpp
          src/formula_lanes.cpp src/formula_program.cpp src/formulas.cpp src/misses.cpp src/misses_lanes.cpp src/grid_check.cpp
          src/plot.cpp src/validate.cpp
          src/time.cpp src/timing.cpp src/timing_optimize.cpp src/properties.cpp src/tracks.cpp src/bake.cpp
          src/scene.cpp src/surface_points.cpp src/opened_package.cpp src/frame_layers.cpp src/frame_snapshot.cpp src/resources.cpp src/range.cpp
          src/loose_curves.cpp src/path_ops.cpp src/outline_capture.cpp src/glyph_nodes.cpp src/reads.cpp src/rig.cpp src/rigs.cpp src/divide.cpp src/skin.cpp src/captures.cpp src/equal_steps.cpp
          src/expr_path.cpp src/linear_path.cpp src/mapped_path.cpp
          src/static_path.cpp
          src/own_time.cpp
          src/curve_clip.cpp
          src/frame_of.cpp
          src/lattice_lines.cpp
          src/step_bake.cpp
          src/external_step.cpp
          src/trail.cpp
          src/path_place.cpp
          src/color_range.cpp src/body_places.cpp
          src/upright.cpp
          src/followed.cpp
          src/sound_gains.cpp
          src/lights.cpp src/sent_light.cpp src/sent_inside.cpp src/sent_light_kept.cpp
          src/names.cpp
          src/sight.cpp
          src/on_screen.cpp
          src/inside.cpp
          src/paint_order.cpp
          src/shaders.cpp
          src/finish.cpp src/bakes.cpp
          src/world_layers.cpp src/view_scene.cpp
          src/tables.cpp src/row_columns.cpp src/row_checks.cpp src/copies.cpp src/lines.cpp src/fields.cpp src/field_kernel.cpp src/scales.cpp
          src/time_changes.cpp
  DEPS pld_formula pld_names pld_eval_depth
  PUBLIC_DEPS pld_ir pld_curve)

# S5's 20 reference expressions and sample points, for K1's tests and K8's CPU-match test; surfaces for triangles by the picture.
pld_library(pld_eval_testing SOURCES testing/reference_exprs.cpp testing/surfaces.cpp PUBLIC_DEPS pld_eval)

pld_test(pld_eval_test
  SOURCES tests/op_table_test.cpp tests/evaluator_test.cpp tests/interval_test.cpp tests/loop_test.cpp
          tests/plot_test.cpp tests/validate_test.cpp tests/time_test.cpp tests/timing_test.cpp
          tests/tracks_test.cpp tests/bake_test.cpp tests/sampled_expr_test.cpp tests/expr_line_test.cpp
          tests/formula_program_test.cpp tests/curve_cubics_test.cpp tests/misses_test.cpp tests/grid_check_test.cpp
  DEPS pld_eval_testing pld_formula)

# A formula's arithmetic in binary32 (shaders/formula), against the table's rules in binary64.
pld_test(pld_eval_f32_test SOURCES tests/f32_test.cpp DEPS pld_eval pld_formula)

# Scene evaluation, FrameSnapshot and keys (K1.d), and frame descriptors (frame_of, K9.c), on packages
# built through K1's stages.
pld_test(pld_eval_scene_test SOURCES tests/scene_test.cpp tests/opened_package_test.cpp tests/reads_test.cpp tests/captures_test.cpp
  tests/sampled_scene_test.cpp tests/static_path_test.cpp tests/equal_steps_test.cpp tests/curve_reuse_test.cpp
  tests/curve_trim_test.cpp tests/loose_curves_test.cpp tests/paint_test.cpp tests/paint_order_test.cpp tests/color_by_test.cpp tests/surface_maps_test.cpp tests/surface_clear_test.cpp tests/cuts_test.cpp tests/marks_test.cpp tests/lights_test.cpp tests/density_test.cpp tests/names_test.cpp tests/shaders_test.cpp tests/finish_test.cpp tests/tables_test.cpp tests/copies_test.cpp tests/forms_test.cpp tests/lines_test.cpp tests/fields_test.cpp tests/field_leaf_test.cpp tests/scales_test.cpp tests/group_test.cpp tests/inside_test.cpp tests/shapes_test.cpp tests/upright_test.cpp tests/rigs_test.cpp tests/followed_test.cpp
  tests/curve_clip_test.cpp tests/frame_of_test.cpp tests/step_bake_test.cpp tests/external_step_test.cpp tests/subset_scene_test.cpp tests/world_layers_test.cpp tests/layer_scene_test.cpp tests/own_time_test.cpp DEPS pld_ir_build)
# 1,190 s under the sanitizers on a quick runner of GitHub's, and most of its runners take 1.6 times as long.
set_tests_properties(pld_eval_scene_test PROPERTIES TIMEOUT 3600)

# C3 V2's path operations, and glyph nodes on built packages; V1's glyph trim and choice.
pld_test(pld_eval_paths_test SOURCES tests/path_ops_test.cpp tests/glyph_nodes_test.cpp tests/glyph_tiling.cpp
          tests/warp_test.cpp tests/glyph_trim_test.cpp tests/glyph_choice_test.cpp
          tests/glyph_choice_eval_test.cpp tests/view_group_digest_test.cpp tests/view_group_test.cpp
          tests/scene_map_test.cpp tests/redraw_slot_test.cpp tests/linear_path_test.cpp tests/mapped_path_test.cpp
  DEPS pld_ir_build pld_typeset pld_render_tier0_overlay)
# C3 V2's goldens of the pinned Manim.
pld_source_paths(tests/path_ops_test.cpp PALLADION_PARITY_GOLDENS=${CMAKE_SOURCE_DIR}/tests/parity/goldens)
pld_source_paths(tests/warp_test.cpp PALLADION_PARITY_GOLDENS=${CMAKE_SOURCE_DIR}/tests/parity/goldens)

# A change of shape inside the object: captured outlines, by hand and against their rule.
pld_test(pld_eval_outlines_test SOURCES tests/outline_capture_test.cpp DEPS pld_ir_build)

# C3 V1's view group through the build job's layout stage (the avoidance pass, K9's and V8's).
pld_test(pld_eval_view_group_build_test SOURCES tests/view_group_build_test.cpp DEPS pld_daemon_build pld_ir_build)

# C3 V8's range evaluator: conservative enclosures over a time range, for the layout stage's avoidance.
pld_test(pld_eval_range_test SOURCES tests/range_test.cpp DEPS pld_ir_build)

# From the package alone (K1.d): a build-time-sampled function and a traced curve,
# written by the SDK in a fixture step, evaluated in a process with no Python.
add_executable(pld_eval_sampled_test tests/sampled_test.cpp)
target_compile_options(pld_eval_sampled_test PRIVATE -Wall -Wextra)
target_link_libraries(pld_eval_sampled_test PRIVATE pld_eval GTest::gtest)
set(_sampled "${CMAKE_CURRENT_BINARY_DIR}/sampled.pldn")
add_test(NAME pld_eval_sampled_package
  COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/py/sampled_scene.py"
          --pld-ir $<TARGET_FILE:pld-ir> --out "${_sampled}")
set_tests_properties(pld_eval_sampled_package PROPERTIES
  FIXTURES_SETUP sampled_package ENVIRONMENT "PYTHONPATH=${CMAKE_SOURCE_DIR}/python")
add_test(NAME pld_eval_sampled COMMAND pld_eval_sampled_test "${_sampled}")
set_tests_properties(pld_eval_sampled PROPERTIES FIXTURES_REQUIRED sampled_package ENVIRONMENT "PATH=")

# C3 V7's plane lattice: the generator's unit tests, and under the 2D camera end to end (snapshot, Tier 0's
# lists and the CPU mirror), M3's registered stability test among them; it reads the SDK's ladder from plane.py.
pld_test(pld_eval_lattice_lines_test SOURCES tests/lattice_lines_test.cpp DEPS pld_ir_build pld_render_tier0_overlay)
target_compile_definitions(pld_eval_lattice_lines_test PRIVATE
  PALLADION_PLANE_PY="${CMAKE_SOURCE_DIR}/python/palladion/plot/plane.py")
# Its bound: the build's defaults, stated (about 20 s release on palladion-cpu, eight threads).
if(PALLADION_SANITIZE)
  set_tests_properties(pld_eval_lattice_lines_test PROPERTIES TIMEOUT 1800)
else()
  set_tests_properties(pld_eval_lattice_lines_test PROPERTIES TIMEOUT 600)
endif()
pld_test_memory(pld_eval_lattice_lines_test 3 3)

# C3 V7's moving regions drawn through the CPU mirror against their constant, polygon-clipped form.
pld_test(pld_eval_region_render_test SOURCES tests/plot_region_render_test.cpp DEPS pld_ir_build pld_render_tier0_overlay)

# The Python side of the table: the tracer's ops, NumPy faithfulness, constant
# evaluation and the build's binding-time diagnostics, through pld-ir.
add_test(NAME pld_eval_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/py")
set_tests_properties(pld_eval_python PROPERTIES
  ENVIRONMENT "PALLADION_PLD_IR=$<TARGET_FILE:pld-ir>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python")

# C3 V7's StepTrail (trail.h): the trail stage, the range, its readers and refusals, on built packages.
pld_test(pld_eval_trail_test SOURCES tests/trail_test.cpp DEPS pld_ir_build)
