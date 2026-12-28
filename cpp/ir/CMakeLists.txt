# cpp/ir/ — owner K1 (C1 FD2): the schema, canonical hash, container, node ids,
# diagnostics registry and the build stages, with the `pld-ir` driver (FD3, FD4, FD5).
find_package(flatbuffers CONFIG REQUIRED)
find_package(blake3 CONFIG REQUIRED)
find_program(PALLADION_PYTHON3 python3 REQUIRED)

set(_schema_dir "${CMAKE_CURRENT_SOURCE_DIR}/schema")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(GLOB _schema_files CONFIGURE_DEPENDS "${_schema_dir}/*.fbs")

# The schema version and the fingerprint its test checks (schema/version.toml).
file(STRINGS "${_schema_dir}/version.toml" _version_line REGEX "^version = [0-9]+$")
string(REGEX REPLACE "^version = " "" PALLADION_SCHEMA_VERSION "${_version_line}")
file(STRINGS "${_schema_dir}/version.toml" _fp_line REGEX "^fingerprint = \"[0-9a-f]+\"$")
string(REGEX REPLACE "^fingerprint = \"([0-9a-f]+)\"$" "\\1" PALLADION_SCHEMA_FINGERPRINT "${_fp_line}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_schema_dir}/version.toml")

# C++ accessors with the object API, and the binary schema (reflection) the
# canonical hash, the dump and the sensitivity test are driven by.
add_custom_command(
  OUTPUT "${_gen}/palladion/schema/palladion_generated.h" "${_gen}/palladion.bfbs"
  COMMAND flatbuffers::flatc --cpp --gen-object-api --gen-all --scoped-enums --gen-name-strings
          -o "${_gen}/palladion/schema" "${_schema_dir}/palladion.fbs"
  COMMAND flatbuffers::flatc --binary --schema --bfbs-builtins --bfbs-filenames "${_schema_dir}"
          -o "${_gen}" "${_schema_dir}/palladion.fbs"
  DEPENDS ${_schema_files}
  COMMENT "flatc: palladion schema"
  VERBATIM)
add_custom_command(
  OUTPUT "${_gen}/binary_schema.cpp"
  COMMAND "${CMAKE_COMMAND}" -DIN=${_gen}/palladion.bfbs -DOUT=${_gen}/binary_schema.cpp
          -DNAME=kBinarySchema -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake"
  DEPENDS "${_gen}/palladion.bfbs" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake"
  VERBATIM)

# The diagnostics registry: every child's file under diagnostics/, one generator
# shared with the Python table (python/palladion/ir/diagnostics.py).
# The glob re-runs configure when a file appears or disappears; the manifest then
# changes (it is rewritten only when its content does), so the table is regenerated
# even for a removed file or an added one with an old timestamp.
file(GLOB _registry_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/diagnostics/*.toml")
list(SORT _registry_files)
set(_registry_manifest "${_gen}/diagnostics_files.txt")
string(REPLACE ";" "\n" _registry_list "${_registry_files}")
file(WRITE "${_registry_manifest}.tmp" "${_registry_list}\n")
file(COPY_FILE "${_registry_manifest}.tmp" "${_registry_manifest}" ONLY_IF_DIFFERENT)
file(REMOVE "${_registry_manifest}.tmp")
set(_registry_py "${CMAKE_SOURCE_DIR}/python/palladion/ir/diagnostics.py")
add_custom_command(
  OUTPUT "${_gen}/palladion/ir/diagnostic_table.h"
  COMMAND "${PALLADION_PYTHON3}" "${_registry_py}" --dir "${CMAKE_CURRENT_SOURCE_DIR}/diagnostics"
          --emit-cpp "${_gen}/palladion/ir/diagnostic_table.h"
  DEPENDS ${_registry_files} "${_registry_manifest}" "${_registry_py}"
  COMMENT "diagnostics registry"
  VERBATIM)
add_custom_target(pld_ir_generated DEPENDS
  "${_gen}/palladion/schema/palladion_generated.h" "${_gen}/palladion/ir/diagnostic_table.h")

pld_library(pld_ir
  SOURCES src/hash.cpp src/encode_plan.cpp src/walk_plan.cpp src/reflect.cpp src/container.cpp src/node_id.cpp src/shape_block.cpp src/field_block.cpp src/diagnostics.cpp
          src/snapshot.cpp src/keys.cpp src/footage.cpp src/picture_file.cpp src/schema_version.cpp "${_gen}/binary_schema.cpp"
  DEPS BLAKE3::blake3
  PUBLIC_DEPS flatbuffers::flatbuffers)
add_dependencies(pld_ir pld_ir_generated)
target_include_directories(pld_ir PUBLIC "${_gen}")
# The version reaches one source file only: a PUBLIC definition would change every
# dependent's compile command, and so miss the compile cache for the whole tree on a bump.
set_source_files_properties(src/schema_version.cpp PROPERTIES
  COMPILE_DEFINITIONS PALLADION_SCHEMA_VERSION=${PALLADION_SCHEMA_VERSION})

# The build stages (build.h) sit above cpp/eval, which holds what they run
# (validation, the timing solve, track resolution, bakes) and itself needs only the
# schema above.
pld_library(pld_ir_build SOURCES src/build.cpp PUBLIC_DEPS pld_ir pld_eval)

add_executable(pld-ir tools/pld_ir.cpp tools/step_record.cpp)
target_compile_options(pld-ir PRIVATE -Wall -Wextra)
target_link_libraries(pld-ir PRIVATE pld_ir_build)

pld_test(pld_ir_test
  SOURCES tests/hash_test.cpp tests/sensitivity_test.cpp tests/container_test.cpp
          tests/node_id_test.cpp tests/diagnostics_test.cpp tests/snapshot_test.cpp tests/keys_test.cpp tests/build_test.cpp
          tests/encode_plan_test.cpp tests/test_support.cpp tests/generated_clip_test.cpp tests/sound_clip_test.cpp tests/claims_test.cpp tests/solve_cli_test.cpp
          tests/external_build_test.cpp tests/light_colour_test.cpp tests/field_block_test.cpp tools/step_record.cpp
  DEPS pld_ir_build)
# generated_clip_test.cpp and solve_cli_test.cpp build their scenes with cpp/eval's test fixture (scene_build.h).
target_include_directories(pld_ir_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
target_compile_definitions(pld_ir_test PRIVATE
  PALLADION_SCHEMA_FINGERPRINT="${PALLADION_SCHEMA_FINGERPRINT}")
pld_source_paths(tests/generated_clip_test.cpp
  PALLADION_ASSET_ID_VECTORS=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/asset_ids.txt)
pld_source_paths(tests/solve_cli_test.cpp PALLADION_PLD_IR=$<TARGET_FILE:pld-ir>)
pld_source_paths(tests/external_build_test.cpp PALLADION_PLD_IR=$<TARGET_FILE:pld-ir>)
# solve_cli_test.cpp and external_build_test.cpp run the tool itself (`pld-ir solve`, `pld-ir build`).
add_dependencies(pld_ir_test pld-ir)
# Tests run under the self-check (self_check.h) in every build: each canonical
# encoding the plan serves is compared with the reflective encoder's.
set_tests_properties(pld_ir_test PROPERTIES ENVIRONMENT "PALLADION_SELF_CHECK=1")

# The Python half of G2's round trip: the SDK writes the wire form, pld-ir builds
# it, and both sides read the package back bit for bit (tests/py).
add_test(NAME pld_ir_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/py")
set_tests_properties(pld_ir_python PROPERTIES
  ENVIRONMENT "PALLADION_PLD_IR=$<TARGET_FILE:pld-ir>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python;PALLADION_SELF_CHECK=1")
