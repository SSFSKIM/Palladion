# Build conventions every directory uses (C1 FD1). Owned by K0.
#
#   pld_library(<target> SOURCES ... [DEPS ...] [PUBLIC_DEPS ...])
#   pld_test(<target> SOURCES ... [DEPS ...] [LABELS ...])
#   pld_rust_staticlib(<target> MANIFEST <Cargo.toml> CRATE <name> INCLUDE <dir> [NATIVE_LIBS ...] [FEATURES ...])
#
# Every C/C++/Objective-C++ translation unit is compiled without floating-point
# contraction and without fast-math (root I3): CPU results compared across
# machines (ir, eval, curve, the strip builder) are bit-identical only under
# that rule, and applying it everywhere keeps code that moves between
# directories from changing its arithmetic. Metal's fast math for compiled
# expression kernels (FD11) is a run-time compiler option and is unaffected.

option(PALLADION_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
# ThreadSanitizer, its own option: it cannot share a binary with AddressSanitizer, and PALLADION_SANITIZE means that
# pair to the directories that test it for their own setup (the preset thread-sanitize; C12 N2's request 7).
option(PALLADION_THREAD_SANITIZE "Build with ThreadSanitizer" OFF)
if(PALLADION_SANITIZE AND PALLADION_THREAD_SANITIZE)
  message(FATAL_ERROR "PALLADION_SANITIZE and PALLADION_THREAD_SANITIZE cannot be on together: ThreadSanitizer cannot share a binary with AddressSanitizer")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)  # no C++ modules here: the scan read every source once more
set(CMAKE_C_STANDARD 17)
set(CMAKE_OBJCXX_STANDARD 23)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Contraction off: no a * b + c is fused into one rounding, so each operation rounds once,
# as IEEE 754 gives it, on every host. The step clip's cross-host statement (C3 AD13: a step
# of correctly rounded operations bakes the same bytes on the gate's Linux and Mac hosts)
# depends on it.
add_compile_options(
  "$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:-ffp-contract=off;-fno-fast-math>")

# The build epoch. Raise it when objects or cache entries made earlier cannot be
# trusted (2: depfiles that named other checkouts; 3: objects filed under another
# text's key, PALLADION_SHARED_OBJECTS below). It is part of every C/C++
# and Rust compile command, so every existing build directory recompiles all of
# its objects in place on its next build and every compiler-cache entry made
# before misses; and a build directory's Cargo target directory from another
# epoch is removed here, at configure, which every build reaches first because
# this file changed.
set(PALLADION_BUILD_EPOCH 3)
add_compile_definitions("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:PALLADION_BUILD_EPOCH=${PALLADION_BUILD_EPOCH}>")
set(_pld_epoch_stamp "${CMAKE_BINARY_DIR}/cargo/.pld-build-epoch")
if(EXISTS "${CMAKE_BINARY_DIR}/cargo")
  set(_pld_cargo_epoch "")
  if(EXISTS "${_pld_epoch_stamp}")
    file(READ "${_pld_epoch_stamp}" _pld_cargo_epoch)
  endif()
  if(NOT _pld_cargo_epoch STREQUAL "${PALLADION_BUILD_EPOCH}")
    message(STATUS "Build epoch ${PALLADION_BUILD_EPOCH}: removing Rust artifacts of an earlier epoch")
    file(REMOVE_RECURSE "${CMAKE_BINARY_DIR}/cargo")
  endif()
endif()
file(WRITE "${_pld_epoch_stamp}" "${PALLADION_BUILD_EPOCH}")

# A sanitizer's report names functions and lines, which the line tables hold. All of Debug's debug information makes a
# test binary 150 to 950 MB, and a tree of them over 30 GB.
if(PALLADION_SANITIZE)
  set(_pld_san -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_pld_san};-O1;-gline-tables-only>")
  add_link_options(-fsanitize=address,undefined)
endif()
if(PALLADION_THREAD_SANITIZE)
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:-fsanitize=thread;-fno-omit-frame-pointer;-O1;-gline-tables-only>")
  add_link_options(-fsanitize=thread)
endif()
# Debug information names files from the build directory, not the checkout: objects are shared between checkouts.
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:-fdebug-compilation-dir=.>")

# A lock change moves the install: refuse a build directory configured for another.
set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/deps.lock")
file(GLOB _pld_lock_fragments CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/deps.d/*.lock")
set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_pld_lock_fragments})
if(DEFINED CACHE{PALLADION_CONFIGURED_INSTALL} AND NOT PALLADION_CONFIGURED_INSTALL STREQUAL PALLADION_INSTALL)
  # Forget every find result (find_package, find_library, pkg-config's own
  # bookkeeping) so the new install's packages are found; CMake's own entries
  # and this project's options stay.
  get_cmake_property(_pld_cache_vars CACHE_VARIABLES)
  foreach(v IN LISTS _pld_cache_vars)
    if(NOT v MATCHES "^CMAKE_" AND NOT v MATCHES "^PALLADION_(SANITIZE|THREAD_SANITIZE|INSTALL|COMPILER|TEST_TIMEOUT|SHARED_OBJECTS)$")
      unset(${v} CACHE)
    endif()
  endforeach()
  message(STATUS "The lock changed since this build directory was configured: dependencies found again")
endif()
set(PALLADION_CONFIGURED_INSTALL "${PALLADION_INSTALL}" CACHE INTERNAL "")

# Compiler cache (sccache): one server and cache per machine. SCCACHE_BASEDIRS stays empty: it would share by the key
# alone and return the storing checkout's dependency file, whose absolute paths leave a later change here unbuilt.
#
# PALLADION_SHARED_OBJECTS lets checkouts share what they compile. sccache reads the headers for its key, and the
# compiler would read them again later: a header that changes in between (a checkout, a sync) would file the new text's
# object under the old text's key, for every checkout to meet. So cmake/sccache-launch hands it one self-contained text.
option(PALLADION_SHARED_OBJECTS "Checkouts share compiled objects" ON)
# Compiles reach sccache through cmake/sccache-launch, which sends a niced gate
# job's compiles to a niced server of their own.
set(PALLADION_SCCACHE "${PALLADION_INSTALL_BIN}/sccache")
if(EXISTS "${PALLADION_SCCACHE}")
  set(_pld_sccache_bin "${PALLADION_SCCACHE}")
  set(PALLADION_SCCACHE "${CMAKE_CURRENT_LIST_DIR}/sccache-launch")
endif()
set(_pld_cache_size "${PALLADION_ENV_SCCACHE_CACHE_SIZE}")
if(DEFINED ENV{PALLADION_SCCACHE_CACHE_SIZE})  # CI's smaller cache
  set(_pld_cache_size "$ENV{PALLADION_SCCACHE_CACHE_SIZE}")
endif()
file(RELATIVE_PATH _pld_source_from_binary "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}")
string(REGEX REPLACE "/$" "" _pld_source_from_binary "${_pld_source_from_binary}")
set(_pld_sccache_shared "")
if(PALLADION_SHARED_OBJECTS)
  set(_pld_sccache_shared
    "PALLADION_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "PALLADION_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "PALLADION_SOURCE_FROM_BINARY=${_pld_source_from_binary}")
endif()
set(_pld_sccache_env
  "PALLADION_SCCACHE_BIN=${_pld_sccache_bin}"
  "SCCACHE_DIR=${PALLADION_ENV_SCCACHE_DIR}"
  "SCCACHE_SERVER_PORT=${PALLADION_ENV_SCCACHE_SERVER_PORT}"
  "SCCACHE_CACHE_SIZE=${_pld_cache_size}"
  ${_pld_sccache_shared}
  # Empty, not absent: a server already running falls back to the setting it was
  # started with.
  "SCCACHE_BASEDIRS="
  # The epoch in every Rust compile's arguments, so in its cache key: every Cargo
  # command in a build passes this list (pld_rust_staticlib, and a child's own
  # Cargo targets beside it), so they agree and do not rebuild each other's output.
  "CARGO_ENCODED_RUSTFLAGS=--cfg=pld_build_epoch_${PALLADION_BUILD_EPOCH}")
if(EXISTS "${PALLADION_SCCACHE}" AND NOT DEFINED ENV{PALLADION_NO_SCCACHE})
  foreach(lang C CXX OBJC OBJCXX)
    set(CMAKE_${lang}_COMPILER_LAUNCHER "${CMAKE_COMMAND};-E;env;${_pld_sccache_env};${PALLADION_SCCACHE}")
  endforeach()
endif()

enable_testing()

# Every test of the build ends if it runs past a bound, by whatever route ctest runs it (a preset,
# --test-dir, a gate job): a test with no TIMEOUT of its own is given this one, at the end of the
# configure. ctest names a test it ends ("***Timeout"). Sized from the gate's records (the K0
# report's "Test bounds"): the slowest test seen without a bound of its own took 119 s in the
# release build and 400 s in the sanitize build, so the defaults were about five times those; at the
# 53rd landing some take 370 to 510 s on the slowest machines, which 600 s left no room for. One that
# runs on a GPU (label gpu, by which gpu-smoke chooses them) has 1800 s in every build: with the
# driver's cache empty, its first lit pipelines alone take 9 to 11 minutes on an L4. A
# test that legitimately needs longer sets its own TIMEOUT, with the reason beside it. ctest's
# --timeout does not lengthen a TIMEOUT; this cache variable does, for a build directory.
set(PALLADION_TEST_TIMEOUT "" CACHE STRING
    "Seconds a test without a TIMEOUT of its own may run (empty: 1200, or 1800 on a GPU and in the sanitize build)")
if(NOT PALLADION_TEST_TIMEOUT STREQUAL "" AND NOT PALLADION_TEST_TIMEOUT MATCHES "^[1-9][0-9]*$")
  # ctest takes a TIMEOUT of 0 as none at all.
  message(FATAL_ERROR "PALLADION_TEST_TIMEOUT is '${PALLADION_TEST_TIMEOUT}': a whole number of seconds above 0, or empty")
endif()
function(_pld_default_test_timeouts dir)
  get_property(tests DIRECTORY "${dir}" PROPERTY TESTS)
  foreach(test IN LISTS tests)
    get_test_property(${test} TIMEOUT DIRECTORY "${dir}" own)
    if(NOT own)
      get_test_property(${test} LABELS DIRECTORY "${dir}" labels)
      if(NOT PALLADION_TEST_TIMEOUT STREQUAL "")
        set(bound "${PALLADION_TEST_TIMEOUT}")
      elseif(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE OR "gpu" IN_LIST labels)
        set(bound 1800)
      else()
        set(bound 1200)
      endif()
      set_tests_properties(${test} DIRECTORY "${dir}" PROPERTIES TIMEOUT ${bound})
    endif()
  endforeach()
  get_property(subdirectories DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(sub IN LISTS subdirectories)
    _pld_default_test_timeouts("${sub}")
  endforeach()
endfunction()
# $PALLADION_TEST_TIMEOUTS ("<test>=<seconds> ...", as this configure sees it) then sets named tests' bounds,
# whatever they were: one slow machine's need, which the tests' own TIMEOUT would give every machine
# (ci/hosts.toml ci_test_timeouts). A name no test has fails the configure, or a renamed test would lose its bound.
function(_pld_named_test_timeouts dir)
  separate_arguments(bounds UNIX_COMMAND "$ENV{PALLADION_TEST_TIMEOUTS}")
  get_property(tests DIRECTORY "${dir}" PROPERTY TESTS)
  foreach(b IN LISTS bounds)
    if(NOT b MATCHES "^([A-Za-z0-9_.-]+)=([1-9][0-9]*)$")
      message(FATAL_ERROR "PALLADION_TEST_TIMEOUTS: '${b}' is not <test>=<whole seconds above 0>")
    endif()
    if(CMAKE_MATCH_1 IN_LIST tests)
      set_tests_properties(${CMAKE_MATCH_1} DIRECTORY "${dir}" PROPERTIES TIMEOUT ${CMAKE_MATCH_2})
      set_property(GLOBAL APPEND PROPERTY _pld_bounded_tests "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  get_property(subdirectories DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(sub IN LISTS subdirectories)
    _pld_named_test_timeouts("${sub}")
  endforeach()
  if(dir STREQUAL CMAKE_SOURCE_DIR)
    get_property(found GLOBAL PROPERTY _pld_bounded_tests)
    foreach(b IN LISTS bounds)
      string(REGEX REPLACE "=.*" "" b "${b}")
      if(NOT b IN_LIST found)
        message(FATAL_ERROR "PALLADION_TEST_TIMEOUTS names ${b}, which is no test of this build")
      endif()
    endforeach()
  endif()
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _pld_default_test_timeouts "${CMAKE_SOURCE_DIR}")
cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _pld_root)
if(CMAKE_SOURCE_DIR STREQUAL _pld_root)  # not the small projects tools/tests configures with this file, under the same environment
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _pld_named_test_timeouts "${CMAKE_SOURCE_DIR}")
endif()

if(PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
  # GoogleTest compiled here, with this build's compiler and sanitizer flags
  # (deps.lock, googletest-src): libc++ marks a vector's spare capacity only in
  # instrumented code, so an uninstrumented GoogleTest growing a vector this
  # binary also instantiates is reported as a container overflow that is not one;
  # and ThreadSanitizer sees only the memory accesses of instrumented code.
  if(NOT IS_DIRECTORY "${PALLADION_ENV_PALLADION_GTEST_SOURCE_DIR}")
    message(FATAL_ERROR "The dependency install has no googletest-src: run tools/bootstrap")
  endif()
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
  add_subdirectory("${PALLADION_ENV_PALLADION_GTEST_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_googletest" EXCLUDE_FROM_ALL SYSTEM)
  set(PALLADION_GTEST_INSTRUMENTED ON)
else()
  find_package(GTest CONFIG REQUIRED)
  set(PALLADION_GTEST_INSTRUMENTED OFF)
endif()

function(pld_library name)
  cmake_parse_arguments(A "" "" "SOURCES;DEPS;PUBLIC_DEPS" ${ARGN})
  add_library(${name} STATIC ${A_SOURCES})
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_include_directories(${name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
  endif()
  target_compile_options(${name} PRIVATE -Wall -Wextra)
  target_link_libraries(${name} PRIVATE ${A_DEPS} PUBLIC ${A_PUBLIC_DEPS})
endfunction()

# The load guard and crash report of GPU test binaries (cmake/gpu_test_guard.cpp). An object
# library: its objects go into each binary whole, so the linker cannot drop the initializer.
# Built only for the binaries that link it, which are GoogleTest binaries.
add_library(pld_gpu_test_guard OBJECT EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/gpu_test_guard.cpp")
find_package(Threads REQUIRED)
target_link_libraries(pld_gpu_test_guard PUBLIC Threads::Threads GTest::gtest)
# No crash report or early exit under a sanitizer (the guard's own macro checks miss some builds).
if(PALLADION_SANITIZE OR CMAKE_CXX_FLAGS MATCHES "-fsanitize")
  target_compile_definitions(pld_gpu_test_guard PRIVATE PLD_GPU_TEST_GUARD_SANITIZED=1)
endif()

function(pld_test name)
  cmake_parse_arguments(A "" "" "SOURCES;DEPS;LABELS" ${ARGN})
  add_executable(${name} ${A_SOURCES})
  target_compile_options(${name} PRIVATE -Wall -Wextra)
  target_link_libraries(${name} PRIVATE ${A_DEPS} GTest::gtest_main)
  # Rust crates from their shared library in the build directory, found from where the test lies: a build directory can
  # be copied whole, a test out of it cannot.
  set_target_properties(${name} PROPERTIES PLD_SHARED_RUST ON BUILD_RPATH_USE_ORIGIN ON)
  if("gpu" IN_LIST A_LABELS)
    target_link_libraries(${name} PRIVATE pld_gpu_test_guard)
  endif()
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES LABELS "${A_LABELS}")
endfunction()

# The GPU suite <name>_gpu_test once more, as <name>_pushes_test, with no GPU: on the trace device (cpp/gpu/testkit), which refuses
# what every device refuses. It runs no kernel, so what the suite says of its pictures counts for nothing here, and neither does its
# exit: a run passes when it opened that device, some test of it wasn't skipped, it came to its end and the layer refused no push. A
# kernel that is given a null pointer which its field isn't marked for is seen here (shaders/gpu/palladion/gpu/push.slang,
# MayBeNullIn). Which pointers are pushed hangs on neither the compiler nor the host, so the release build on Linux runs these alone.
function(pld_pushes_test name)
  if(APPLE OR PALLADION_SANITIZE OR PALLADION_THREAD_SANITIZE)
    return()
  endif()
  add_test(NAME ${name}_pushes_test COMMAND ${name}_gpu_test)
  set_tests_properties(${name}_pushes_test PROPERTIES TIMEOUT 600
    ENVIRONMENT "PALLADION_GPU_EXECUTOR=trace-vulkan;GTEST_COLOR=no;GTEST_FILTER=*"
    PASS_REGULAR_EXPRESSION "trace-vulkan: device .*\\[ +(OK|FAILED) +\\] .*\\[==========\\] [1-9][0-9]* tests? from [0-9]+ test suites? ran"
    FAIL_REGULAR_EXPRESSION "is pushed a null pointer;bytes ends before pointer;is not one of the pass's")
endfunction()

# The most memory of its own that a test holds, in GB, in the release build and in the sanitizer's:
# pld_test_memory(name GB SANITIZED_GB), for one that holds 2 or more in either. GitHub's runners have 16 GB, and one that runs
# out is ended with "received a shutdown signal": no test fails, and no log is left. So of the tests that hold 2 one runs at a
# time, and one of 8 or more beside nothing at all. The gate prints what fills a hosted runner every 15 s (`gate: memory:`),
# which names the next one.
function(pld_test_memory name gb sanitized)
  if(PALLADION_SANITIZE)
    set(gb ${sanitized})
  endif()
  if(gb GREATER_EQUAL 8)
    set_tests_properties(${name} PROPERTIES RUN_SERIAL TRUE)
  elseif(gb GREATER_EQUAL 2)
    set_tests_properties(${name} PROPERTIES RESOURCE_LOCK memory)
  endif()
endfunction()

# Paths a source of this directory is to know, as string literals: pld_source_paths(tests/x_test.cpp NAME=path...).
# Given to that source alone, not to its target: a compile that is told an absolute path is shared with no other
# checkout (cmake/sccache-launch).
function(pld_source_paths source)
  foreach(d IN LISTS ARGN)
    string(REGEX REPLACE "^([A-Z0-9_]+)=(.*)$" "\\1=\"\\2\"" d "${d}")
    set_property(SOURCE "${source}" APPEND PROPERTY COMPILE_DEFINITIONS "${d}")
  endforeach()
endfunction()

# A Rust crate built by Cargo into this build directory (one target directory
# per build directory: a shared one would serialize builds on Cargo's lock and
# let worktrees overwrite each other's library). Third-party crates are shared
# across worktrees through sccache, and the crate's own outputs through a
# per-machine store keyed by its content (cmake/rust_prebuilt.py): a build whose
# crate content the machine has built before runs no Cargo. TESTS (release only)
# also builds the crate's test executables, which `${PALLADION_RUST_PREBUILT} test`
# runs (pld_rust_test). FEATURES are the crate's Cargo features for this build (part of the
# store's key, as every argument of the Cargo command is).
set(PALLADION_RUST_PREBUILT "${CMAKE_CURRENT_LIST_DIR}/rust_prebuilt.py")
function(pld_rust_staticlib name)
  cmake_parse_arguments(A "TESTS" "MANIFEST;CRATE;INCLUDE" "NATIVE_LIBS;FEATURES" ${ARGN})
  find_program(PALLADION_CARGO cargo HINTS "$ENV{HOME}/.cargo/bin" REQUIRED)
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(profile release)
    set(flag --release)
  else()
    set(profile debug)
    set(flag "")
  endif()
  set(target_dir "${CMAKE_BINARY_DIR}/cargo")
  set(lib "${target_dir}/${profile}/lib${A_CRATE}.a")
  set(wrapper "")
  if(EXISTS "${PALLADION_SCCACHE}" AND NOT DEFINED ENV{PALLADION_NO_SCCACHE})
    set(wrapper "RUSTC_WRAPPER=${PALLADION_SCCACHE}" ${_pld_sccache_env})
  endif()
  set(tests "")
  if(A_TESTS AND profile STREQUAL "release")
    set(tests --tests)
  endif()
  set(features "")
  if(A_FEATURES)
    if(tests)
      # pld_rust_test's `cargo test`, on a store miss, would build the tests again without them.
      message(FATAL_ERROR "pld_rust_staticlib(${name}): FEATURES with TESTS in a release build is not supported")
    endif()
    list(JOIN A_FEATURES "," joined)
    set(features --features "${joined}")
  endif()
  get_filename_component(crate_dir "${A_MANIFEST}" DIRECTORY)
  set(prebuilt "${Python3_EXECUTABLE}" "${PALLADION_RUST_PREBUILT}")
  set(args --crate-dir "${crate_dir}" --crate-name ${A_CRATE} --target-dir "${target_dir}" --profile ${profile} ${tests}
           -- "${PALLADION_CARGO}" build --quiet --locked --manifest-path "${A_MANIFEST}" ${flag} ${features})
  add_custom_target(${name}_cargo ALL
    COMMAND ${CMAKE_COMMAND} -E env ${wrapper} ${prebuilt} build ${args}
    BYPRODUCTS "${lib}" "${lib}.placed"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "cargo build ${A_CRATE} (${profile})"
    VERBATIM)
  if(tests)  # a target of its own: what links the library does not wait for the tests to compile
    add_custom_target(${name}_rust_tests ALL
      COMMAND ${CMAKE_COMMAND} -E env ${wrapper} ${prebuilt} build-tests ${args}
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      COMMENT "cargo test --no-run ${A_CRATE}"
      VERBATIM)
    add_dependencies(${name}_rust_tests ${name}_cargo)
  endif()
  add_library(${name}_static STATIC IMPORTED GLOBAL)
  # A library from the store can be older than what was linked here from another one: its .placed file says it changed.
  set_target_properties(${name}_static PROPERTIES IMPORTED_LOCATION "${lib}" INTERFACE_LINK_DEPENDS "${lib}.placed")
  target_link_libraries(${name}_static INTERFACE ${A_NATIVE_LIBS})
  add_dependencies(${name}_static ${name}_cargo)
  # The same code as one shared library, exporting the C interface (pld_*) alone. A build has some sixty tests that
  # link the crate, whose code is 75 MB in each when it is linked in: over a third of a build directory.
  add_library(${name}_shared SHARED EXCLUDE_FROM_ALL "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/rust_shared.cpp")
  set_target_properties(${name}_shared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
  target_link_libraries(${name}_shared PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,${name}_static>")
  if(APPLE)
    target_link_options(${name}_shared PRIVATE "LINKER:-exported_symbol,_pld_*" LINKER:-dead_strip)
  else()
    target_link_options(${name}_shared PRIVATE
      "LINKER:--version-script=${CMAKE_CURRENT_FUNCTION_LIST_DIR}/rust_shared.map" LINKER:--gc-sections)
    set_target_properties(${name}_shared PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/rust_shared.map")
  endif()
  # What links ${name} gets the static library, so that a program is one file; a test (pld_test) gets the shared one.
  add_library(${name} INTERFACE)
  target_include_directories(${name} INTERFACE "${A_INCLUDE}")
  target_link_libraries(${name} INTERFACE
    "$<IF:$<BOOL:$<TARGET_PROPERTY:PLD_SHARED_RUST>>,${name}_shared,${name}_static>")
endfunction()

# The tests pld_rust_staticlib(... TESTS) built, as a ctest test: the stored test
# executables on a hit, `cargo test` otherwise (it then only runs what was built).
function(pld_rust_test name)
  cmake_parse_arguments(A "" "MANIFEST" "" ${ARGN})
  get_filename_component(crate_dir "${A_MANIFEST}" DIRECTORY)
  set(env "")
  if(EXISTS "${PALLADION_SCCACHE}" AND NOT DEFINED ENV{PALLADION_NO_SCCACHE})
    set(env "RUSTC_WRAPPER=${PALLADION_SCCACHE}" ${_pld_sccache_env})
  endif()
  add_test(NAME ${name}
    COMMAND ${CMAKE_COMMAND} -E env ${env}
            "${Python3_EXECUTABLE}" "${PALLADION_RUST_PREBUILT}" test --crate-dir "${crate_dir}" --target-dir "${CMAKE_BINARY_DIR}/cargo"
            -- "${PALLADION_CARGO}" test --quiet --locked --release --manifest-path "${A_MANIFEST}"
    WORKING_DIRECTORY "${crate_dir}")
endfunction()
