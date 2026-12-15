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

# Programs: a name the install provides (python3, flatc, slangc, cmake and ninja
# on Linux) resolves to the install's program whatever PATH the configure runs
# under (a login shell's, a tools/env call that began before the install
# existed): find_program searches CMAKE_PROGRAM_PATH before PATH, and a cached
# result naming such a program in another directory is looked up again.
# FindPython looks at frameworks first on macOS, so its interpreter is named
# outright. tools/lib/check_build_deps.py applies the same rule after a build.
execute_process(
  COMMAND "${CMAKE_CURRENT_LIST_DIR}/../tools/env" --program-path "${PALLADION_INSTALL}"
  OUTPUT_VARIABLE PALLADION_PROGRAM_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
  COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\n" ";" PALLADION_PROGRAM_PATH "${PALLADION_PROGRAM_PATH}")
list(PREPEND CMAKE_PROGRAM_PATH ${PALLADION_PROGRAM_PATH})
list(REMOVE_DUPLICATES CMAKE_PROGRAM_PATH)
# A program's name with any version suffix removed: python3.14 is a python. A name
# that still has a dot (gfx.slang, libfoo.so) is not a program.
set(_pld_version_suffix "[-.]?[0-9]+(\\.[0-9]+)*$")
set(_pld_names "")
set(_pld_dirs "")
foreach(d IN LISTS PALLADION_PROGRAM_PATH)
  file(REAL_PATH "${d}" _pld_real)
  list(APPEND _pld_dirs "${_pld_real}")
  file(GLOB _pld_progs LIST_DIRECTORIES false "${d}/*")
  foreach(f IN LISTS _pld_progs)
    get_filename_component(n "${f}" NAME)
    string(REGEX REPLACE "${_pld_version_suffix}" "" n "${n}")
    if(NOT n MATCHES "\\.")
      list(APPEND _pld_names "${n}")
    endif()
  endforeach()
endforeach()
# The install's cmake (Linux) runs the configure, or the build would mix two.
if(EXISTS "${PALLADION_INSTALL_BIN}/cmake")
  file(REAL_PATH "${PALLADION_INSTALL_BIN}/cmake" _pld_cmake)
  file(REAL_PATH "${CMAKE_COMMAND}" _pld_running)
  if(NOT _pld_cmake STREQUAL _pld_running)
    message(FATAL_ERROR "This configure runs ${CMAKE_COMMAND}; the dependency install's cmake is "
      "${PALLADION_INSTALL_BIN}/cmake. Run it inside tools/env (tools/env cmake --preset <preset>).")
  endif()
endif()
# The Ninja generator takes ninja-build ahead of ninja on PATH: name the install's.
if(CMAKE_GENERATOR MATCHES "Ninja" AND EXISTS "${PALLADION_INSTALL_BIN}/ninja")
  set(CMAKE_MAKE_PROGRAM "${PALLADION_INSTALL_BIN}/ninja" CACHE FILEPATH "The dependency install's ninja" FORCE)
endif()
get_property(_pld_in_try_compile GLOBAL PROPERTY IN_TRY_COMPILE)
if(NOT _pld_in_try_compile)
  get_cmake_property(_pld_cache_vars CACHE_VARIABLES)
  foreach(v IN LISTS _pld_cache_vars)
    if(v MATCHES "^CMAKE_" AND NOT v STREQUAL "CMAKE_MAKE_PROGRAM")
      continue()  # CMake's own entries: the launcher is checked above, the compilers are set below
    endif()
    get_property(_pld_value CACHE "${v}" PROPERTY VALUE)
    if(NOT _pld_value MATCHES "^/[^;]*$" OR IS_DIRECTORY "${_pld_value}")
      continue()
    endif()
    get_filename_component(n "${_pld_value}" NAME)
    string(REGEX REPLACE "${_pld_version_suffix}" "" n "${n}")
    get_filename_component(_pld_dir "${_pld_value}" DIRECTORY)
    if(EXISTS "${_pld_dir}")
      file(REAL_PATH "${_pld_dir}" _pld_dir)
    endif()
    if(n IN_LIST _pld_names AND NOT _pld_dir IN_LIST _pld_dirs)
      message(STATUS "${v} named ${_pld_value}, outside the dependency install, which provides it: looking it up again")
      unset("${v}" CACHE)
    endif()
  endforeach()
endif()
find_program(_pld_python3 python3 PATHS ${PALLADION_PROGRAM_PATH} NO_DEFAULT_PATH NO_CACHE REQUIRED)
set(Python3_EXECUTABLE "${_pld_python3}" CACHE FILEPATH "The dependency install's Python (cmake/toolchain.cmake)" FORCE)
set(Python3_EXECUTABLE "${_pld_python3}")  # also when a lock change has cleared the cache (Palladion.cmake)

# Compilers: Apple clang on macOS, clang-20 on Linux (with gcc-14's libstdc++).
if(CMAKE_HOST_APPLE)
  # The SDK, named outright. Apple clang given no -isysroot finds the SDK itself and adds
  # -I/usr/local/include, which is searched ahead of every -isystem directory: a machine's
  # Homebrew headers there (zstd.h, libavcodec/) then won over the dependency install's.
  # Given -isysroot it adds the SDK's usr/local/include, after them. CMake 4 passes no
  # -isysroot unless CMAKE_OSX_SYSROOT is set. tools/lib/check_build_deps.py fails a
  # build that read a header from anywhere but the checkout, the install, the toolchain
  # and the SDK.
  execute_process(COMMAND xcrun --sdk macosx --show-sdk-path
    OUTPUT_VARIABLE _pld_sdk OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  set(CMAKE_OSX_SYSROOT "${_pld_sdk}" CACHE PATH "The macOS SDK (cmake/toolchain.cmake)" FORCE)
  # and the toolchain /usr/bin/clang runs now, for the check after the build
  execute_process(COMMAND xcrun --find clang
    OUTPUT_VARIABLE _pld_clang OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  set(PALLADION_COMPILER "${_pld_clang}" CACHE INTERNAL "")
  set(CMAKE_C_COMPILER /usr/bin/clang)
  set(CMAKE_CXX_COMPILER /usr/bin/clang++)
  set(CMAKE_OBJC_COMPILER /usr/bin/clang)
  set(CMAKE_OBJCXX_COMPILER /usr/bin/clang++)
else()
  find_program(PALLADION_CLANG clang-20 REQUIRED)
  find_program(PALLADION_CLANGXX clang++-20 REQUIRED)
  # The linker: lld-20, which the lock installs beside clang-20. clang links with GNU ld unless told,
  # and CMAKE_LINKER does not reach the driver. A linker type (CMake 3.29; Linux always configures
  # with the install's cmake, above) reaches every target, CMake's own probes (try_compile) and build
  # directories configured before it alike, so a probe links as the targets do: an lld-only flag in
  # CMAKE_EXE_LINKER_FLAGS (--shuffle-sections, --symbol-ordering-file) fails no compiler check.
  # It compiles nothing differently; the linked code is placed differently. Why lld: the same linker
  # on every Linux host, links 7 to 11 times faster than GNU ld's (palladion-cpu, 2026-12-14), and the
  # linker that hot-path layout work in the release build targets.
  find_program(PALLADION_LLD ld.lld-20 REQUIRED)
  set(CMAKE_LINKER_TYPE PALLADION_LLD)
  foreach(lang C CXX)
    set(CMAKE_${lang}_USING_LINKER_PALLADION_LLD "--ld-path=${PALLADION_LLD}")
  endforeach()
  set(CMAKE_C_COMPILER "${PALLADION_CLANG}")
  set(CMAKE_CXX_COMPILER "${PALLADION_CLANGXX}")
  set(PALLADION_COMPILER "${PALLADION_CLANGXX}" CACHE INTERNAL "")  # for the check after the build
endif()
