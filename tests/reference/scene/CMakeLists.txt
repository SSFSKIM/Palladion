# tests/reference/scene/ — the exact renderer's 3D part (C9; docs/doperpowers/plans/2026-12-24-p1-c9-exact-renderer.md).
# It takes a package and its evaluated values and nothing of the engine's renderer. Its authors never read cpp/render,
# cpp/scene, cpp/curve, cpp/rhi, cpp/gpu or shaders: what those approximate, this draws from the documents.
pld_library(pld_reference_scene
  SOURCES sample.cpp tree.cpp lobe.cpp look.cpp world.cpp frame.cpp package.cpp
  DEPS OpenColorIO::OpenColorIO pld_eval pld_reference_paint_scene PUBLIC_DEPS pld_ir)
target_include_directories(pld_reference_scene PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
  target_compile_options(pld_reference_scene PUBLIC -march=x86-64-v3)  # four boxes at once; no contraction still
endif()
target_compile_options(pld_reference_scene PUBLIC $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-missing-designated-field-initializers>)
add_executable(pld-exact-frame pld_exact_frame.cpp)
target_compile_options(pld-exact-frame PRIVATE -Wall -Wextra)
target_link_libraries(pld-exact-frame PRIVATE pld_reference_scene pld_reference_paint_scene pld_eval pld_reference)
# The two looks' definition: data, read through OpenColorIO.
target_compile_definitions(pld-exact-frame PRIVATE PALLADION_AGX_OCIO="${CMAKE_SOURCE_DIR}/cpp/render/frame/colour/agx.ocio")
set_target_properties(pld-exact-frame PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_test(pld_reference_scene_test SOURCES tests/scene_test.cpp tests/schema_test.cpp DEPS pld_reference_scene LABELS reference)
add_test(NAME pld_exact_frame_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set_tests_properties(pld_exact_frame_python PROPERTIES LABELS reference
  ENVIRONMENT "PLD_IR=$<TARGET_FILE:pld-ir>;PLD_EXACT_FRAME=$<TARGET_FILE:pld-exact-frame>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python")
# It takes nothing of the engine's renderer: neither a header nor a library.
add_test(NAME pld_exact_frame_apart
  COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/apart.py" "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
set_tests_properties(pld_exact_frame_apart PROPERTIES LABELS reference)

# The light study's exporter (spikes/film-light/stage.md).
add_executable(pld-film-stage "${CMAKE_SOURCE_DIR}/spikes/film-light/stage.cpp")
target_link_libraries(pld-film-stage PRIVATE pld_reference_scene pld_reference_paint_scene pld_eval pld_reference)
target_include_directories(pld-film-stage PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(pld-film-stage PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
