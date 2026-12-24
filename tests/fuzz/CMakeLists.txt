# tests/fuzz/ — owner C9: coverage-guided fuzz targets (README.md). In the `sanitize` build each target
# replays its regressions, one ctest test a target; with PALLADION_FUZZ, which run_fuzz.sh turns on in a
# build directory of its own (Linux: Apple's toolchain has no libFuzzer), each is a libFuzzer binary.
option(PALLADION_FUZZ "Link tests/fuzz against libFuzzer" OFF)

function(pld_fuzz name)
  cmake_parse_arguments(A "" "" "SOURCES;DEPS" ${ARGN})
  set(target pld_fuzz_${name})
  if(PALLADION_FUZZ)
    add_executable(${target} ${A_SOURCES})
    target_link_options(${target} PRIVATE -fsanitize=fuzzer)
  else()
    add_executable(${target} ${A_SOURCES} src/replay_main.cpp src/no_mutator.cpp)
    add_test(NAME ${target} COMMAND ${target} "${CMAKE_CURRENT_SOURCE_DIR}/regressions/${name}")
    set_tests_properties(${target} PROPERTIES LABELS fuzz TIMEOUT 120)
  endif()
  target_compile_options(${target} PRIVATE -Wall -Wextra)
  target_link_libraries(${target} PRIVATE ${A_DEPS})
endfunction()

if(PALLADION_SANITIZE)
  pld_fuzz(package SOURCES src/package_fuzz.cpp src/package_mutator.cpp src/package_sites.cpp
           DEPS pld_daemon_build pld_eval pld_ir)
  if(PALLADION_FUZZ_TYPESET)  # the crate built with coverage counters (run_fuzz.sh), apart from the shared store
    pld_fuzz(typeset SOURCES src/typeset_fuzz.cpp DEPS "${PALLADION_FUZZ_TYPESET}")
    target_include_directories(pld_fuzz_typeset PRIVATE "${CMAKE_SOURCE_DIR}/rust/palladion_typeset/include")
  else()
    pld_fuzz(typeset SOURCES src/typeset_fuzz.cpp DEPS pld_typeset)
  endif()
  pld_fuzz(pldn SOURCES src/pldn_fuzz.cpp DEPS pld_ir)
  pld_fuzz(ipc SOURCES src/ipc_fuzz.cpp DEPS pld_daemon_ipc)
endif()
