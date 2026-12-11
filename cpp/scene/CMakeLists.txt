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
          src/varies.cpp src/writer.cpp src/open.cpp src/worker.cpp src/verify.cpp
  DEPS BLAKE3::blake3
  PUBLIC_DEPS pld_ir pld_eval)
pld_scene_private_eval(pld_scene)

# The tool for the gate and for measurement (frame_program.h, verify.h).
add_executable(pld-scene tools/pld_scene.cpp)
target_compile_options(pld-scene PRIVATE -Wall -Wextra)
target_link_libraries(pld-scene PRIVATE pld_scene)
set_target_properties(pld-scene PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The key's contract: cases that take the key as a function from a description to a hash
# (palladion/scene/testing/key_contract.h).
pld_library(pld_scene_key_contract SOURCES testing/key_contract.cpp PUBLIC_DEPS pld_scene GTest::gtest)

# Records, hashes and their goldens, the bridge over K4's closed-form fixtures (S3's and K6's, by
# their OBJECT libraries; nothing under tests/reference/ is edited), and validation.
pld_test(pld_scene_test SOURCES tests/hashes_test.cpp tests/bridge_test.cpp tests/validate_test.cpp
  DEPS pld_scene pld_scene_key_contract pld_closedform_s3 pld_closedform_k6)
pld_scene_private_eval(pld_scene_test)
target_compile_definitions(pld_scene_test PRIVATE PLD_SCENE_GOLDENS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/golden_leaves.txt")

# The key's contract with N1's key, sections_digest.
pld_test(pld_scene_key_contract_test SOURCES tests/key_contract_test.cpp DEPS pld_scene_key_contract)
pld_scene_private_eval(pld_scene_key_contract_test)
