# cpp/scene/ — C12 N1 (plan docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.md): the frame
# description (contract NX1), its hashes (NX2), the snapshot bridge, and the key's contract as a
# test library that N3 links with its own key.
find_package(blake3 CONFIG REQUIRED)

# The evaluator's private header (cpp/eval/src/scene_impl.h, read and never edited; the plan's D1)
# is reached through an include directory granted to N1's own targets alone: PRIVATE on each of
# them, never PUBLIC and never on pld_eval, so a rename there fails N1's compile and nobody else's.
function(pld_scene_private_eval target)
  target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/src")
endfunction()

pld_library(pld_scene
  SOURCES src/hashes.cpp src/description.cpp src/bridge.cpp src/frame_block.cpp
          src/varies.cpp src/own_times.cpp src/still.cpp src/layers.cpp src/presence.cpp src/writer.cpp src/open.cpp src/worker.cpp src/verify.cpp src/scene_cache.cpp
          src/math_identity.cpp src/leaf4.cpp src/path_hasher.cpp src/compose.cpp src/compare.cpp src/view_forms.cpp src/readers.cpp src/carry.cpp
          src/pictures.cpp src/shaders.cpp src/shader_says.cpp src/rest.cpp src/around.cpp src/light_keys.cpp src/light_scene.cpp src/moments.cpp src/cutting.cpp src/planes.cpp src/clouds.cpp src/cloud_rows.cpp
  PUBLIC_DEPS pld_ir pld_eval BLAKE3::blake3 DEPS pld_shaderc_code)  # BLAKE3 public: encoder.h holds its hasher
pld_scene_private_eval(pld_scene)
target_link_libraries(pld_scene PRIVATE ${CMAKE_DL_LIBS})  # math_identity.cpp: dlsym, dladdr

# The tool for the gate and for measurement (frame_program.h, verify.h).
add_executable(pld-scene tools/pld_scene.cpp)
target_compile_options(pld-scene PRIVATE -Wall -Wextra)
target_link_libraries(pld-scene PRIVATE pld_scene)
set_target_properties(pld-scene PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The key's contract: cases that take the key as a function from a description to a hash
# (palladion/scene/testing/key_contract.h).
pld_library(pld_scene_key_contract SOURCES testing/key_contract.cpp testing/package_cases.cpp testing/planes_reference.cpp
  DEPS pld_ir_build PUBLIC_DEPS pld_scene GTest::gtest)
# The package cases build with cpp/eval/tests/'s kit, included from where it is (never edited).
target_include_directories(pld_scene_key_contract PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

# Records, hashes and their goldens, the bridge over K4's closed-form fixtures (S3's and K6's, by
# their OBJECT libraries; nothing under tests/reference/ is edited), and validation.
pld_test(pld_scene_test SOURCES tests/hashes_test.cpp tests/bridge_test.cpp tests/validate_test.cpp tests/leaf4_test.cpp tests/path_hasher_test.cpp tests/compose_test.cpp
  tests/readers_census_test.cpp tests/mirrors_test.cpp tests/moments_test.cpp
  DEPS pld_scene pld_scene_key_contract pld_closedform_s3 pld_closedform_k6)
pld_scene_private_eval(pld_scene_test)
# leaf4_test.cpp and path_hasher_test.cpp read the many-input routine's prototype (src/blake3_many.h), N1's own.
target_include_directories(pld_scene_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(_scene_data ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
pld_source_paths(tests/hashes_test.cpp PLD_SCENE_GOLDENS=${_scene_data}/golden_leaves.txt)
pld_source_paths(tests/leaf4_test.cpp PLD_SCENE_LEAF4_GOLDENS=${_scene_data}/golden_leaf4.txt)
pld_source_paths(tests/readers_census_test.cpp PLD_SCENE_CENSUS=${_scene_data}/readers_census.txt PLD_SOURCE_ROOT=${CMAKE_SOURCE_DIR})
pld_source_paths(tests/mirrors_test.cpp PLD_SCENE_MIRRORS=${_scene_data}/mirrors.txt PLD_SOURCE_ROOT=${CMAKE_SOURCE_DIR})

# The key's contract with N1's key, sections_digest.
pld_test(pld_scene_key_contract_test SOURCES tests/key_contract_test.cpp DEPS pld_scene_key_contract)
pld_scene_private_eval(pld_scene_key_contract_test)

# N1's corpus (the plan's D9): packages built with cpp/eval/tests/'s kit, included from where it
# is and never edited, each compared with the present evaluator in every mode (corpus.h).
function(pld_scene_kit target)
  pld_scene_private_eval(${target})
  target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests" "${CMAKE_CURRENT_SOURCE_DIR}/src")
endfunction()
pld_test(pld_scene_corpus_test SOURCES tests/corpus_test.cpp tests/reads_test.cpp tests/generators_test.cpp
  tests/opening_test.cpp tests/carry_test.cpp tests/pin_traffic_test.cpp tests/redraw_slot_scene_test.cpp
  tests/linear_path_scene_test.cpp tests/presence_test.cpp tests/shutter_opening_test.cpp tests/frame_block_test.cpp tests/runs3_test.cpp tests/density_test.cpp tests/lines_test.cpp tests/still_test.cpp tests/layers_test.cpp tests/world_test.cpp tests/planes_test.cpp tests/time_changes_test.cpp tests/shaders_test.cpp tests/around_test.cpp tests/footage_test.cpp tests/light_keys_test.cpp
  tests/copies_test.cpp tests/sky_picture_test.cpp tests/shapes_test.cpp tests/finish_test.cpp tests/own_times_test.cpp tests/clear_test.cpp tests/one_number_test.cpp tests/view_test.cpp
  DEPS pld_scene pld_scene_key_contract pld_ir_build)
pld_scene_kit(pld_scene_corpus_test)

# Drawings on planes against the exact renderer's own arithmetic of them (tests/reference/paint), which alone includes both.
pld_test(pld_scene_planes_judged_test SOURCES tests/planes_judged_test.cpp DEPS pld_scene pld_ir_build pld_reference_paint_scene)
pld_scene_kit(pld_scene_planes_judged_test)
target_include_directories(pld_scene_planes_judged_test PRIVATE "${CMAKE_SOURCE_DIR}/tests/reference/paint/src")

# The sparse fixture (D9): glyph tiling with one glyph moving, by cpp/eval/tests/'s tiling writer
# (glyph_tiling.cpp, compiled from where it is and never edited) and the typesetting library.
# One binary (hand runs take it whole), run by ctest as shards: gtest's own sharding (GTEST_TOTAL_SHARDS,
# GTEST_SHARD_INDEX) gives each test to exactly one shard, so the preset's ctest jobs run them across cores, as the
# loop's model test is run (cpp/render/loop). Whole on one core the sanitize build took about 888 s of the hosted gate's
# lane, the suite's heaviest test. gtest deals the tests in their order, round robin. Measured under the sanitize preset
# on palladion-eng1, alone, the nine take 11.0, 9.7, 5.0, 2.3, 1.6, 115.6, 0 (release only), and the camera move's two
# motions 197.9 (VPan) and 208.2 s (VZoom), the camera move a case per motion so that they deal apart; four shards
# deal them as 220.8, 125.3, 5.0 and 200.3 s (three gave 13.3, 209.3 and 328.8; five, 210.5 at best), and the four
# run side by side took 271.5, 151.7, 4.8 and 261.6 s. In release the shards' sums of the tests alone are about 66, 75,
# 29 and 29 s. Each shard's COST is those seconds, so ctest starts the long ones first. A test added
# ahead of these deals them again: remeasure when the slowest shard moves off its floor (the cover check holds whatever
# the deal). Each shard names its filter (`*`), so a GTEST_FILTER left in the environment cannot drop tests from it.
# pld_scene_sparse_shards_cover reads the shards as ctest registered them and fails unless they are indices 0 to N-1 of
# N, each once, each running this binary over every test (tests/shards_cover.cmake).
add_executable(pld_scene_sparse_test tests/sparse_test.cpp "${CMAKE_SOURCE_DIR}/cpp/eval/tests/glyph_tiling.cpp")
target_compile_options(pld_scene_sparse_test PRIVATE -Wall -Wextra)
target_link_libraries(pld_scene_sparse_test PRIVATE pld_scene pld_ir_build pld_typeset GTest::gtest_main)
pld_scene_kit(pld_scene_sparse_test)
set(_pld_scene_sparse_shards 4)
if(PALLADION_SANITIZE)
  set(_pld_scene_sparse_costs 221 125 5 200)
else()
  set(_pld_scene_sparse_costs 66 75 29 29)
endif()
# The corpus and the sparse fixture compare every mode with the self-check on in release, whatever
# route ctest is run by (the release test preset sets the same); a Debug build has it on always.
# Under the sanitizer a few costly cases run smaller or with the self-check on for one walk
# (tests/corpus.h, kSanitized).
# Its bound is three times what a slow hosted runner took (more than 600 s, 163 on a build host).
set_tests_properties(pld_scene_corpus_test PROPERTIES ENVIRONMENT "PALLADION_SELF_CHECK=1" TIMEOUT 1800)
math(EXPR _pld_scene_sparse_last "${_pld_scene_sparse_shards} - 1")
foreach(i RANGE ${_pld_scene_sparse_last})
  add_test(NAME pld_scene_sparse_test_shard_${i} COMMAND pld_scene_sparse_test --gtest_filter=*)
  list(GET _pld_scene_sparse_costs ${i} _pld_scene_sparse_cost)
  set_tests_properties(pld_scene_sparse_test_shard_${i} PROPERTIES
    ENVIRONMENT "PALLADION_SELF_CHECK=1;GTEST_TOTAL_SHARDS=${_pld_scene_sparse_shards};GTEST_SHARD_INDEX=${i}"
    COST ${_pld_scene_sparse_cost})
endforeach()
pld_test_memory(pld_scene_sparse_test_shard_2 7 1)  # its frame of 800,000 draws; the other three hold 1.6 at most
add_test(NAME pld_scene_sparse_shards_cover
  COMMAND ${CMAKE_COMMAND} -DCTEST=${CMAKE_CTEST_COMMAND} -DBUILD=${CMAKE_BINARY_DIR}
          -DBIN=$<TARGET_FILE:pld_scene_sparse_test> -DDIR=${CMAKE_CURRENT_BINARY_DIR}
          -DPREFIX=pld_scene_sparse_test_shard_ -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/shards_cover.cmake)
set_tests_properties(pld_scene_sparse_shards_cover PROPERTIES TIMEOUT 120)

# pld-scene's measurement commands run on a package's edges (one with an empty overlay step).
pld_test(pld_scene_tool_test SOURCES tests/tool_test.cpp DEPS pld_scene pld_ir_build)
pld_scene_kit(pld_scene_tool_test)
target_compile_definitions(pld_scene_tool_test PRIVATE PLD_SCENE_TOOL="$<TARGET_FILE:pld-scene>")
add_dependencies(pld_scene_tool_test pld-scene)

# The math census (D12): the math symbols pld-scene imports, each in one of the plan's two lists.
pld_test(pld_scene_math_census_test SOURCES tests/math_census_test.cpp DEPS pld_scene)
target_compile_definitions(pld_scene_math_census_test PRIVATE PLD_SCENE_TOOL="$<TARGET_FILE:pld-scene>")
add_dependencies(pld_scene_math_census_test pld-scene)
