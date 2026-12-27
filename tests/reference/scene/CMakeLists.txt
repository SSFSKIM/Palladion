# tests/reference/scene/ — the exact renderer's 3D part (C9; docs/doperpowers/plans/2026-12-24-p1-c9-exact-renderer.md).
# It takes a package and its evaluated values and nothing of the engine's renderer. Its authors never read cpp/render,
# cpp/scene, cpp/curve, cpp/rhi, cpp/gpu or shaders: what those approximate, this draws from the documents.
pld_library(pld_reference_scene
  SOURCES tree.cpp skin.cpp moving.cpp formulas.cpp clear.cpp lobe.cpp look.cpp finish.cpp air.cpp lines.cpp written.cpp effects.cpp paints.cpp clips.cpp world.cpp frame.cpp package.cpp
  DEPS OpenColorIO::OpenColorIO pld_eval PUBLIC_DEPS pld_ir pld_reference_paint_scene)
target_include_directories(pld_reference_scene PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# A package's shaders are made into code for the processor as they are met, by this slangc or by SLANG_DIR's.
set_source_files_properties(written.cpp PROPERTIES COMPILE_DEFINITIONS PALLADION_SLANG_DIR="${PALLADION_ENV_SLANG_DIR}")
target_link_libraries(pld_reference_scene PRIVATE ${CMAKE_DL_LIBS})
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
  target_compile_options(pld_reference_scene PUBLIC -march=x86-64-v3)  # four boxes at once; no contraction still
endif()
target_compile_options(pld_reference_scene PUBLIC $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-missing-designated-field-initializers>)
add_executable(pld-exact-frame pld_exact_frame.cpp)
target_compile_options(pld-exact-frame PRIVATE -Wall -Wextra)
target_link_libraries(pld-exact-frame PRIVATE pld_reference_scene pld_reference_paint_scene pld_eval pld_reference)
# The look film as it was: data, read through OpenColorIO.
target_compile_definitions(pld-exact-frame PRIVATE PALLADION_AGX_OCIO="${CMAKE_SOURCE_DIR}/cpp/render/frame/colour/agx.ocio")
set_target_properties(pld-exact-frame PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_test(pld_reference_scene_test SOURCES tests/scene_test.cpp tests/lobes_test.cpp tests/lines_test.cpp tests/finish_test.cpp tests/look_test.cpp tests/schema_test.cpp tests/skin_test.cpp tests/clear_test.cpp tests/moving_test.cpp tests/formulas_test.cpp tests/clips_test.cpp tests/sparing_main.cpp DEPS pld_reference_scene pld_eval pld_eval_depth pld_ir_build LABELS reference exact)  # ci/areas.toml says when a gate run has them
target_compile_definitions(pld_reference_scene_test PRIVATE PALLADION_AGX_OCIO="${CMAKE_SOURCE_DIR}/cpp/render/frame/colour/agx.ocio")
set_tests_properties(pld_reference_scene_test PROPERTIES TIMEOUT 2400  # over 600 s on a hosted runner
  ENVIRONMENT "GTEST_FILTER=-ExactSceneSchema.*")
if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  target_compile_definitions(pld_reference_scene_test PRIVATE PLD_SANITIZED=1)
endif()
# The one file of shaders/ that is read here: what authors write against, which every package holds (C9, 2026-12-25).
target_compile_definitions(pld_reference_scene_test PRIVATE PALLADION_PACKAGE_MODULE="${CMAKE_SOURCE_DIR}/shaders/package/palladion/shader.slang")
# What the package can hold against what this renderer knows of: a second's work, wherever the schema or the SDK changes.
add_test(NAME pld_reference_scene_schema COMMAND pld_reference_scene_test --gtest_filter=ExactSceneSchema.*)
set_tests_properties(pld_reference_scene_schema PROPERTIES LABELS "reference;exact-reads")
# Under a sanitizer each test walks its way once with few points, and its figures are left to the release build (tests/conftest.py).
set(_judged)
set(_plain)
set(_sanitized 0)
if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  set(_judged -O)
  set(_plain --assert=plain)
  set(_sanitized 1)
endif()
add_test(NAME pld_exact_frame_python
  COMMAND "${PALLADION_PYTHON3}" ${_judged} -m pytest -q ${_plain} --durations=10 "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set_tests_properties(pld_exact_frame_python PROPERTIES LABELS "reference;exact-reads" TIMEOUT 2400  # 840 s on a loaded machine, the solids cut open and the air 320 of them
  ENVIRONMENT "PLD_IR=$<TARGET_FILE:pld-ir>;PLD_EXACT_FRAME=$<TARGET_FILE:pld-exact-frame>;PLD_SANITIZED=${_sanitized};PALLADION_BUILD=${CMAKE_BINARY_DIR};PYTHONPATH=${CMAKE_SOURCE_DIR}/python:${CMAKE_SOURCE_DIR}/python/palladion_materializer/src")
# It takes nothing of the engine's renderer: neither a header nor a library.
add_test(NAME pld_exact_frame_apart
  COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/apart.py" "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
set_tests_properties(pld_exact_frame_apart PROPERTIES LABELS "reference;exact")
