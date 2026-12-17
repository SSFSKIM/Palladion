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
  SOURCES src/hashes.cpp src/description.cpp src/bridge.cpp
          src/varies.cpp src/writer.cpp src/open.cpp src/worker.cpp src/verify.cpp src/scene_cache.cpp
          src/math_identity.cpp src/leaf4.cpp src/compose.cpp src/compare.cpp src/view_forms.cpp src/readers.cpp src/carry.cpp
  PUBLIC_DEPS pld_ir pld_eval BLAKE3::blake3)  # BLAKE3 public: encoder.h holds its hasher
pld_scene_private_eval(pld_scene)
target_link_libraries(pld_scene PRIVATE ${CMAKE_DL_LIBS})  # math_identity.cpp: dlsym, dladdr

# The tool for the gate and for measurement (frame_program.h, verify.h).
add_executable(pld-scene tools/pld_scene.cpp)
target_compile_options(pld-scene PRIVATE -Wall -Wextra)
target_link_libraries(pld-scene PRIVATE pld_scene)
set_target_properties(pld-scene PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The key's contract: cases that take the key as a function from a description to a hash
# (palladion/scene/testing/key_contract.h).
pld_library(pld_scene_key_contract SOURCES testing/key_contract.cpp testing/package_cases.cpp
  DEPS pld_ir_build PUBLIC_DEPS pld_scene GTest::gtest)
# The package cases build with cpp/eval/tests/'s kit, included from where it is (never edited).
target_include_directories(pld_scene_key_contract PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

# Records, hashes and their goldens, the bridge over K4's closed-form fixtures (S3's and K6's, by
# their OBJECT libraries; nothing under tests/reference/ is edited), and validation.
pld_test(pld_scene_test SOURCES tests/hashes_test.cpp tests/bridge_test.cpp tests/validate_test.cpp tests/leaf4_test.cpp tests/compose_test.cpp
  tests/readers_census_test.cpp
  DEPS pld_scene pld_scene_key_contract pld_closedform_s3 pld_closedform_k6)
pld_scene_private_eval(pld_scene_test)
# leaf4_test.cpp reads the many-input routine's prototype (src/blake3_many.h), N1's own.
target_include_directories(pld_scene_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(pld_scene_test PRIVATE PLD_SCENE_GOLDENS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/golden_leaves.txt"
  PLD_SCENE_LEAF4_GOLDENS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/golden_leaf4.txt"
  PLD_SCENE_CENSUS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/readers_census.txt" PLD_SOURCE_ROOT="${CMAKE_SOURCE_DIR}")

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
  tests/opening_test.cpp tests/carry_test.cpp DEPS pld_scene pld_scene_key_contract pld_ir_build)
pld_scene_kit(pld_scene_corpus_test)

# The sparse fixture (D9): glyph tiling with one glyph moving, by cpp/eval/tests/'s tiling writer
# (glyph_tiling.cpp, compiled from where it is and never edited) and the typesetting library.
pld_test(pld_scene_sparse_test SOURCES tests/sparse_test.cpp "${CMAKE_SOURCE_DIR}/cpp/eval/tests/glyph_tiling.cpp"
  DEPS pld_scene pld_ir_build pld_typeset)
pld_scene_kit(pld_scene_sparse_test)
# The corpus and the sparse fixture compare every mode with the self-check on in release, whatever
# route ctest is run by (the release test preset sets the same); a Debug build has it on always.
# Under the sanitizer a few costly cases run smaller or with the self-check on for one walk
# (tests/corpus.h, kSanitized).
set_tests_properties(pld_scene_corpus_test pld_scene_sparse_test PROPERTIES ENVIRONMENT "PALLADION_SELF_CHECK=1")

# pld-scene's measurement commands run on a package's edges (one with an empty overlay step).
pld_test(pld_scene_tool_test SOURCES tests/tool_test.cpp DEPS pld_scene pld_ir_build)
pld_scene_kit(pld_scene_tool_test)
target_compile_definitions(pld_scene_tool_test PRIVATE PLD_SCENE_TOOL="$<TARGET_FILE:pld-scene>")
add_dependencies(pld_scene_tool_test pld-scene)

# The math census (D12): the math symbols pld-scene imports, each in one of the plan's two lists.
pld_test(pld_scene_math_census_test SOURCES tests/math_census_test.cpp DEPS pld_scene)
target_compile_definitions(pld_scene_math_census_test PRIVATE PLD_SCENE_TOOL="$<TARGET_FILE:pld-scene>")
add_dependencies(pld_scene_math_census_test pld-scene)

# Private closed-package exposure diagnostic; no renderer or preset change.
add_executable(pld-shutter-probe EXCLUDE_FROM_ALL tests/shutter_probe.cpp tests/shutter_colour.cpp)
pld_scene_kit(pld-shutter-probe)
target_link_libraries(pld-shutter-probe PRIVATE pld_scene pld_ir_build pld_render_tier0_overlay GTest::gtest_main)
