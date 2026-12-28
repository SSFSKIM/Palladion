# tests/reference/paint/ — the exact renderer's 2D part (C9, `exact-2d`): a picture as the definition
# page has it (picture.h), drawn by exact area (overlay.h) and, to judge that, point by point
# (point_picture.h). It includes nothing of the engine's renderer. A gate run has the tests labelled `exact` only where
# the change touches the exact renderer itself, and `exact-reads` with what it reads too (ci/areas.toml).
pld_library(pld_reference_paint SOURCES src/outline.cpp src/image.cpp src/net.cpp src/ramp.cpp src/edge.cpp src/lit.cpp src/mix.cpp src/overlay.cpp src/cells.cpp src/soft.cpp src/streak.cpp src/slant.cpp src/order.cpp src/rays.cpp src/layers.cpp src/world.cpp src/spread.cpp)
pld_library(pld_reference_paint_points SOURCES src/point_picture.cpp src/point_world.cpp PUBLIC_DEPS pld_reference_paint)

pld_test(pld_reference_paint_test
  SOURCES tests/random_picture.cpp tests/agree_test.cpp tests/world_test.cpp tests/slant_test.cpp tests/widths_test.cpp tests/given_test.cpp tests/code_test.cpp
  DEPS pld_reference_paint_points LABELS reference exact)
# The random pictures take most of the time: a family each, side by side.
set_tests_properties(pld_reference_paint_test PROPERTIES ENVIRONMENT "GTEST_FILTER=-Agree.*:Blur.AnyPicture:World.Still:World.Moving:World.SoftEdges:World.Lit:Slant.Still:Slant.Moving:Slant.Meeting:Slant.MeetingInMotion:Slant.SoftEdges:Slant.Lit:*.GivenStill:*.GivenMoving:*.GivenMeeting")
foreach(family Agree.Fills Agree.Strokes Agree.Widths Agree.Tilted Agree.TiltedPaints Agree.TiltedBlurs Agree.Streaks Agree.StreaksOfPaints Agree.Gradients Agree.Groups Agree.Images
        Agree.OnNets Agree.Lit Agree.LitOnNets Agree.LitPaints Agree.LitPaintsOnNets Agree.Shadows Agree.ShadowsOnNets Agree.Torn Agree.TornOnNets Agree.TornStreaks Agree.LitAndBlurred Agree.Edges Agree.Grain Agree.GrainOnNets Agree.BlurredEdges
        Agree.BlurredImages Agree.Blurs Blur.AnyPicture World.Still World.Moving World.SoftEdges World.Lit Slant.Still Slant.Moving Slant.Meeting Slant.MeetingInMotion Slant.SoftEdges Slant.Lit World.GivenStill World.GivenMoving Slant.GivenStill Slant.GivenMoving Slant.GivenMeeting)
  add_test(NAME pld_reference_paint_${family} COMMAND pld_reference_paint_test --gtest_filter=${family})
  set_tests_properties(pld_reference_paint_${family} PROPERTIES LABELS "reference;exact" TIMEOUT 1800)  # Edges and Grain took 470 to over 600 s on a Mac, beside other suites
endforeach()
target_include_directories(pld_reference_paint_test PRIVATE src)  # soft.h: a blurred picture by itself

# From a package. The evaluator's headers alone: nothing of cpp/curve, whose strokes the engine draws.
pld_library(pld_reference_paint_scene SOURCES src/standing.cpp src/leaning.cpp src/scene_picture.cpp src/flat_frame.cpp
  PUBLIC_DEPS pld_reference_paint pld_eval pld_ir DEPS pld_typeset)
add_executable(pld-exact-flat tools/pld_exact_flat.cpp)
target_compile_options(pld-exact-flat PRIVATE -Wall -Wextra)
target_link_libraries(pld-exact-flat PRIVATE pld_reference_scene pld_reference_paint_scene pld_reference)
set_target_properties(pld-exact-flat PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(pld-exact-judge tools/pld_exact_judge.cpp)
target_compile_options(pld-exact-judge PRIVATE -Wall -Wextra)
target_link_libraries(pld-exact-judge PRIVATE pld_reference_scene pld_reference_paint_scene pld_reference_paint_points pld_reference)
set_target_properties(pld-exact-judge PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_test(pld_reference_paint_layer_test SOURCES tests/layer_test.cpp tests/lit_test.cpp DEPS pld_reference_paint_scene pld_ir_build LABELS reference exact)
target_include_directories(pld_reference_paint_layer_test PRIVATE src)

# Packages made by the SDK, their pixels worked out by hand; and what the sources include.
add_test(NAME pld_reference_paint_packages
  COMMAND "${PLD_PYTHON3}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(pld_reference_paint_packages PROPERTIES LABELS "reference;exact"
  ENVIRONMENT "PYTHONPATH=${CMAKE_SOURCE_DIR}/python;PALLADION_BUILD=${CMAKE_BINARY_DIR}")
