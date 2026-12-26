# tests/reference/ — the reference harness of G5 (C1 K4; owner K4). It judges the renderer,
# so it links nothing from cpp/render/, cpp/curve/ or the strip code: its expectations are
# computed independently on the CPU. Commands land in <build>/bin/.
find_package(ZLIB REQUIRED)

pld_library(pld_reference
  SOURCES src/pdl.cpp src/exact.cpp src/image.cpp src/compare.cpp
  PUBLIC_DEPS ZLIB::ZLIB)

# OpenColorIO only behind the colour comparison, so the rest needs nothing but zlib.
find_package(OpenColorIO CONFIG REQUIRED)
pld_library(pld_reference_ocio SOURCES src/ocio_check.cpp DEPS OpenColorIO::OpenColorIO PUBLIC_DEPS pld_reference)

set(_pld_ref_bin "${CMAKE_BINARY_DIR}/bin")
foreach(tool pld_exact:pld_reference pld_compare:pld_reference pld_ocio_check:pld_reference_ocio)
  string(REPLACE ":" ";" pair ${tool})
  list(GET pair 0 src)
  list(GET pair 1 lib)
  string(REPLACE "_" "-" exe ${src})
  add_executable(${exe} tools/${src}.cpp)
  target_compile_options(${exe} PRIVATE -Wall -Wextra)
  target_link_libraries(${exe} PRIVATE ${lib})
  set_target_properties(${exe} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_pld_ref_bin}")
endforeach()

# The closed-form fixture runner (K4.b): K1's schema and snapshot validator, OpenColorIO for
# the tone maps of OpenColorIO views. Fixtures live in OBJECT libraries, so a runner binary
# keeps every registration it links (closedform/include/palladion/reference/closedform.h).
pld_library(pld_closedform
  SOURCES closedform/src/closedform.cpp closedform/src/cli.cpp closedform/src/kit.cpp
  DEPS OpenColorIO::OpenColorIO PUBLIC_DEPS pld_ir)
target_include_directories(pld_closedform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/closedform/include")
pld_source_paths(closedform/src/closedform.cpp PLD_SOURCE_ROOT=${CMAKE_SOURCE_DIR})  # the view configs' place
add_library(pld_closedform_s3 OBJECT closedform/fixtures/s3.cpp)
target_compile_options(pld_closedform_s3 PRIVATE -Wall -Wextra)
target_link_libraries(pld_closedform_s3 PUBLIC pld_closedform)
add_library(pld_closedform_c9 OBJECT closedform/fixtures/c9.cpp)
target_compile_options(pld_closedform_c9 PRIVATE -Wall -Wextra)
target_link_libraries(pld_closedform_c9 PUBLIC pld_closedform)
add_library(pld_closedform_c4 OBJECT closedform/fixtures/c4.cpp)
target_compile_options(pld_closedform_c4 PRIVATE -Wall -Wextra)
target_link_libraries(pld_closedform_c4 PUBLIC pld_closedform)
add_executable(pld-closedform tools/pld_closedform.cpp)
target_compile_options(pld-closedform PRIVATE -Wall -Wextra)
target_link_libraries(pld-closedform PRIVATE pld_closedform_s3 pld_closedform_c9 pld_closedform_c4)
set_target_properties(pld-closedform PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_pld_ref_bin}")
pld_test(pld_closedform_test SOURCES closedform/tests/closedform_test.cpp DEPS pld_closedform_s3 pld_closedform_c9 pld_closedform_c4 LABELS reference)
target_compile_definitions(pld_closedform_test PRIVATE PLD_FILM_LOOK_PAGE="${CMAKE_SOURCE_DIR}/docs/doperpowers/specs/2026-12-25-c4-film-look.md")

find_program(PLD_PYTHON3 python3 REQUIRED)
set(_pld_ref_fixtures "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
add_test(NAME pld_reference_generate
  COMMAND "${PLD_PYTHON3}" "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/generate.py" --out "${_pld_ref_fixtures}")
set_tests_properties(pld_reference_generate PROPERTIES LABELS reference FIXTURES_SETUP pld_ref_fixtures)

pld_test(pld_reference_test
  SOURCES tests/pdl_test.cpp tests/exact_test.cpp tests/compare_test.cpp tests/ocio_test.cpp
  DEPS pld_reference_ocio LABELS reference)
set_tests_properties(pld_reference_test PROPERTIES FIXTURES_REQUIRED pld_ref_fixtures
  ENVIRONMENT "PLD_FIXTURE_DIR=${_pld_ref_fixtures}")

# The fixture generators (Python): byte-identical output on every host, and the end-to-end
# path generator -> pld-exact -> pld-compare; and geometry/'s judge on made errors.
add_test(NAME pld_reference_fixtures
  COMMAND "${PLD_PYTHON3}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}/fixtures" "${CMAKE_CURRENT_SOURCE_DIR}/geometry"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(pld_reference_fixtures PROPERTIES LABELS reference
  ENVIRONMENT "PLD_BIN=${_pld_ref_bin}")

# The exact renderer (C9): 2D by exact area, and whole scenes.
add_subdirectory(paint)
add_subdirectory(scene)
