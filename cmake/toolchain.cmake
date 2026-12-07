# Palladion toolchain (C1 FD1): one compiler family on both platforms, and the
# dependency install that this source tree's lock names. CMakePresets.json
# points every configure preset here.

# The install: tools/env is the one implementation of the lock hash.
if(NOT PALLADION_INSTALL)
  execute_process(
    COMMAND "${CMAKE_CURRENT_LIST_DIR}/../tools/env" --install-dir
    OUTPUT_VARIABLE PALLADION_INSTALL OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
endif()
if(NOT EXISTS "${PALLADION_INSTALL}/env.cmake")
  message(FATAL_ERROR
    "No dependency install for this lock at ${PALLADION_INSTALL}.\n"
    "Run tools/bootstrap (once per machine and lock).")
endif()
include("${PALLADION_INSTALL}/env.cmake")
# A build directory configured against an install that has since been removed
# (tools/bootstrap --gc) still names that install's ninja: look for it again.
if(DEFINED CACHE{CMAKE_MAKE_PROGRAM} AND NOT EXISTS "${CMAKE_MAKE_PROGRAM}")
  unset(CMAKE_MAKE_PROGRAM CACHE)
endif()
list(PREPEND CMAKE_PREFIX_PATH ${PALLADION_PREFIXES})
list(REMOVE_DUPLICATES CMAKE_PREFIX_PATH)

# Programs: a name the install provides (python3, flatc, slangc, ninja on Linux)
# resolves to the install's program whatever PATH the configure runs under (a
# login shell's, a tools/env call that began before the install existed):
# find_program searches CMAKE_PROGRAM_PATH before PATH. FindPython looks at
# frameworks first on macOS, so its interpreter is named outright.
# tools/lib/check_build_deps.py fails a build directory that cached otherwise.
execute_process(
  COMMAND "${CMAKE_CURRENT_LIST_DIR}/../tools/env" --program-path
  OUTPUT_VARIABLE PALLADION_PROGRAM_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
  COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\n" ";" PALLADION_PROGRAM_PATH "${PALLADION_PROGRAM_PATH}")
list(PREPEND CMAKE_PROGRAM_PATH ${PALLADION_PROGRAM_PATH})
list(REMOVE_DUPLICATES CMAKE_PROGRAM_PATH)
find_program(_pld_python3 python3 PATHS ${PALLADION_PROGRAM_PATH} NO_DEFAULT_PATH NO_CACHE REQUIRED)
set(Python3_EXECUTABLE "${_pld_python3}" CACHE FILEPATH "The dependency install's Python (cmake/toolchain.cmake)" FORCE)
set(Python3_EXECUTABLE "${_pld_python3}")  # also when a lock change has cleared the cache (Palladion.cmake)

# Compilers: Apple clang on macOS, clang-20 on Linux (with gcc-14's libstdc++).
if(CMAKE_HOST_APPLE)
  set(CMAKE_C_COMPILER /usr/bin/clang)
  set(CMAKE_CXX_COMPILER /usr/bin/clang++)
  set(CMAKE_OBJC_COMPILER /usr/bin/clang)
  set(CMAKE_OBJCXX_COMPILER /usr/bin/clang++)
else()
  find_program(PALLADION_CLANG clang-20 REQUIRED)
  find_program(PALLADION_CLANGXX clang++-20 REQUIRED)
  set(CMAKE_C_COMPILER "${PALLADION_CLANG}")
  set(CMAKE_CXX_COMPILER "${PALLADION_CLANGXX}")
endif()
