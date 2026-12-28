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

# One binary, run by ctest as shards: gtest's own sharding deals its cases in turn (cpp/scene/CMakeLists.txt has the same). In
# release all of them take 10,200 processor seconds (WhatSurfacesSendOn 1,100 of them, TheGlowOfWhatALampStandsIn 900), a shard
# 190 to 1,450 and at most 0.9 GB; each draws with eight threads. The limit is eight times what the longest takes alone on a
# hosted runner's four processors. Deal and measure anew where one grows past 2,000. The label `exact`: ci/areas.toml says when a
# gate run has them.
add_executable(pld_reference_scene_test tests/scene_test.cpp tests/lobes_test.cpp tests/lines_test.cpp tests/finish_test.cpp tests/look_test.cpp tests/schema_test.cpp tests/skin_test.cpp tests/clear_test.cpp tests/moving_test.cpp tests/formulas_test.cpp tests/clips_test.cpp tests/sparing_main.cpp)
target_compile_options(pld_reference_scene_test PRIVATE -Wall -Wextra)
target_link_libraries(pld_reference_scene_test PRIVATE pld_reference_scene pld_eval pld_eval_depth pld_ir_build GTest::gtest)
set_target_properties(pld_reference_scene_test PROPERTIES PLD_SHARED_RUST ON BUILD_RPATH_USE_ORIGIN ON)  # as pld_test's
target_compile_definitions(pld_reference_scene_test PRIVATE PALLADION_AGX_OCIO="${CMAKE_SOURCE_DIR}/cpp/render/frame/colour/agx.ocio")
if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  target_compile_definitions(pld_reference_scene_test PRIVATE PLD_SANITIZED=1)  # tests/sparing_main.cpp
endif()
set(_pld_reference_scene_costs 1331 547 728 187 281 1451 1408 767 1157 741 737 822)  # processor seconds in release
list(LENGTH _pld_reference_scene_costs _pld_reference_scene_shards)
math(EXPR _pld_reference_scene_last "${_pld_reference_scene_shards} - 1")
# The preset's eight places share the machine's processors, so eight threads fill 64 / processors of them (PROCESSORS), all eight on
# a hosted runner. Counted as one each, three of them left the five tests beside them a seventh of a processor there, and seven ran
# out of their time.
cmake_host_system_information(RESULT _pld_processors QUERY NUMBER_OF_LOGICAL_CORES)
if(_pld_processors LESS 8)
  set(_pld_processors 8)
endif()
math(EXPR _pld_places "(64 + ${_pld_processors} - 1) / ${_pld_processors}")
foreach(i RANGE ${_pld_reference_scene_last})
  list(GET _pld_reference_scene_costs ${i} _pld_reference_scene_cost)
  add_test(NAME pld_reference_scene_test_shard_${i} COMMAND pld_reference_scene_test --gtest_filter=*)
  set_tests_properties(pld_reference_scene_test_shard_${i} PROPERTIES LABELS "reference;exact" TIMEOUT 3000 PROCESSORS ${_pld_places} COST ${_pld_reference_scene_cost}
    ENVIRONMENT "GTEST_TOTAL_SHARDS=${_pld_reference_scene_shards};GTEST_SHARD_INDEX=${i}")
endforeach()
add_test(NAME pld_reference_scene_shards_cover
  COMMAND ${CMAKE_COMMAND} -DCTEST=${CMAKE_CTEST_COMMAND} -DBUILD=${CMAKE_BINARY_DIR}
          -DBIN=$<TARGET_FILE:pld_reference_scene_test> -DDIR=${CMAKE_CURRENT_BINARY_DIR}
          -DPREFIX=pld_reference_scene_test_shard_ -P ${CMAKE_SOURCE_DIR}/cpp/scene/tests/shards_cover.cmake)
set_tests_properties(pld_reference_scene_shards_cover PROPERTIES LABELS "reference;exact" TIMEOUT 120)
# The one file of shaders/ that is read here: what authors write against, which every package holds (C9, 2026-12-25).
target_compile_definitions(pld_reference_scene_test PRIVATE PALLADION_PACKAGE_MODULE="${CMAKE_SOURCE_DIR}/shaders/package/palladion/shader.slang"
  PALLADION_FIELD_COLOURS="${CMAKE_SOURCE_DIR}/python/palladion/shader/numbers.slang")  # and what the SDK gives a package that shows a field in colours
# What the package can hold against what this renderer knows of: a second's work, wherever the schema or the SDK changes.
add_test(NAME pld_reference_scene_schema COMMAND pld_reference_scene_test --gtest_filter=ExactSceneSchema.*)
set_tests_properties(pld_reference_scene_schema PROPERTIES LABELS "reference;exact-reads")
math(EXPR _pld_places "(${_pld_places} + 1) / 2")  # it draws with a thread for every two processors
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
set_tests_properties(pld_exact_frame_python PROPERTIES LABELS "reference;exact-reads" TIMEOUT 4800 PROCESSORS ${_pld_places}  # 1,150 processor seconds, about two at once; the solids cut open and the air 250 of its 670 s
  ENVIRONMENT "PLD_IR=$<TARGET_FILE:pld-ir>;PALLADION_PLD_IR=$<TARGET_FILE:pld-ir>;PLD_EXACT_FRAME=$<TARGET_FILE:pld-exact-frame>;PLD_SANITIZED=${_sanitized};PALLADION_BUILD=${CMAKE_BINARY_DIR};PYTHONPATH=${CMAKE_SOURCE_DIR}/python:${CMAKE_SOURCE_DIR}/python/palladion_materializer/src")
# It takes nothing of the engine's renderer: neither a header nor a library.
add_test(NAME pld_exact_frame_apart
  COMMAND "${PALLADION_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/apart.py" "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
set_tests_properties(pld_exact_frame_apart PROPERTIES LABELS "reference;exact")
