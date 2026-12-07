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
if(PALLADION_SANITIZE AND APPLE)
  # libc++ annotates vectors for ASan only in instrumented code, and the installed GoogleTest is
  # not instrumented: when its registration grows a vector<int> through this binary's
  # instrumented growth path, ASan reports a false overflow (seen on the Mac only; libstdc++
  # does not annotate by default). Container-overflow detection is off for this binary alone.
  set_tests_properties(pld_reference_test PROPERTIES
    ENVIRONMENT_MODIFICATION "ASAN_OPTIONS=string_append::detect_container_overflow=0")
endif()

# The fixture generators (Python): byte-identical output on every host, and the end-to-end
# path generator -> pld-exact -> pld-compare.
add_test(NAME pld_reference_fixtures
  COMMAND "${PLD_PYTHON3}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(pld_reference_fixtures PROPERTIES LABELS reference
  ENVIRONMENT "PLD_BIN=${_pld_ref_bin}")
