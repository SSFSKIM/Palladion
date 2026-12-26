# cpp/daemon/core/ — owner K3 (C1 FD2, FD14, contract Y8): palladiond: the engine build
# id, the job registry K9 extends, the server loop, the `measure`, `import_svg`, `shape` and `shutdown` jobs,
# and the executable, written to build/<preset>/bin/palladiond.
find_package(blake3 CONFIG REQUIRED)
find_program(PALLADION_PYTHON3 python3 REQUIRED)

pld_library(pld_daemon_core
  SOURCES src/build_id.cpp src/jobs.cpp src/measure.cpp src/alone.cpp src/vector.cpp src/builtin_jobs.cpp src/job_queue.cpp
          src/server.cpp src/driver_cache.cpp
  DEPS BLAKE3::blake3 pld_typeset pld_daemon_item_outline pld_daemon_font_files pld_ir
  PUBLIC_DEPS pld_daemon_ipc)

add_executable(palladiond src/palladiond.cpp)
target_compile_options(palladiond PRIVATE -Wall -Wextra)
# A host that can render can build: the SDK's build (its stepped bake, the solve) runs the
# `pld-ir` beside it, so a targeted build of palladiond also builds pld-ir.
add_dependencies(palladiond pld-ir)
# K9's jobs register themselves (PALLADION_DAEMON_JOBS in jobs.h): link that library
# whole so no registration is dropped for want of a reference.
target_link_libraries(palladiond PRIVATE pld_daemon_core "$<LINK_LIBRARY:WHOLE_ARCHIVE,pld_daemon_jobs>")
if(APPLE)
  # Metal's compiler service, which the renderer reaches over XPC, is visible only to a
  # process that links Metal (the test job test.xpc reaches it; K9's renderer links it too).
  target_link_libraries(palladiond PRIVATE "-framework Metal")
endif()
set_target_properties(palladiond PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# The `measure`, `import_svg` and `shape` jobs without the daemon (K3.i): what the typesetting tool's provider asks
# (palladion.glyphs.structure.TypesetToolProvider), so it reports what the job reports.
add_executable(pld-measure src/pld_measure.cpp)
target_compile_options(pld-measure PRIVATE -Wall -Wextra)
target_link_libraries(pld-measure PRIVATE pld_daemon_core pld_typeset)
set_target_properties(pld-measure PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_test(pld_daemon_core_test SOURCES tests/core_test.cpp DEPS pld_daemon_core pld_daemon_item_outline pld_typeset BLAKE3::blake3)
pld_test(pld_daemon_job_queue_test SOURCES tests/job_queue_test.cpp DEPS pld_daemon_core)

# A typeset item's outline as resource bytes (item_outline.h): written by K9's typeset stage,
# hashed by the measure job (C3 AD9). Its own library, so the build stage links it without
# the daemon.
pld_library(pld_daemon_item_outline SOURCES src/item_outline.cpp DEPS pld_ir PUBLIC_DEPS pld_typeset)
pld_test(pld_daemon_item_outline_test SOURCES tests/item_outline_test.cpp DEPS pld_daemon_item_outline pld_ir)

# The font files a text names, given to the typesetting library from the blob store: for the measure
# job and the build's typeset stage, which links it without the daemon.
pld_library(pld_daemon_font_files SOURCES src/font_files.cpp DEPS pld_ir pld_curve pld_typeset)

# K3.c's tests: the daemon through the Python client, as separate processes
# (tests/py/test_daemon.py); and K3.i's, the tool's provider against the daemon
# (tests/py/test_tool_provider.py), whose short-lived pld-measure ends under LeakSanitizer in
# the sanitize build (tests/lsan.supp says what it suppresses and why). They run in this build's daemon, so the sanitize build
# runs them under AddressSanitizer and UndefinedBehaviorSanitizer.
# Its bound: the slowest whole run seen, 114 s release (the hosted runner) and 311 s sanitize
# (palladion-cpu at a load of 31), about five times over, which also leaves room for one test to
# run to its own bound (TEST_BOUND in tests/py/daemon_test_bound.py, 300 s) while the rest finish.
# PYTHONUNBUFFERED: what pytest wrote survives a run that ctest ends.
if(PALLADION_SANITIZE)
  set(_pld_daemon_python_bound 1500)
else()
  set(_pld_daemon_python_bound 600)
endif()
add_test(NAME pld_daemon_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/py")
set_tests_properties(pld_daemon_python PROPERTIES
  ENVIRONMENT "PALLADION_DAEMON=$<TARGET_FILE:palladiond>;PALLADION_TYPESET_TOOL=$<TARGET_FILE:pld-measure>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan.supp;PYTHONUNBUFFERED=1"
  TIMEOUT ${_pld_daemon_python_bound})

# C3's bake session (contract Y8 as amended for the Python stepped bake): the daemon with
# the session's fake driver (tests/session_jobs.cpp, the test-only jobs test.session and
# test.stall_loop) linked in beside every job palladiond has, so the session is proved with
# no step stage; and its tests, the session's and the client's, as separate processes
# (tests/session/). The overlap test of the atomic writer is a unit test here too.
pld_library(pld_daemon_session_test_jobs SOURCES tests/session_jobs.cpp DEPS pld_ir PUBLIC_DEPS pld_daemon_core)
add_executable(pld-session-testd src/palladiond.cpp)
target_compile_options(pld-session-testd PRIVATE -Wall -Wextra)
target_link_libraries(pld-session-testd PRIVATE pld_daemon_core "$<LINK_LIBRARY:WHOLE_ARCHIVE,pld_daemon_jobs>"
  "$<LINK_LIBRARY:WHOLE_ARCHIVE,pld_daemon_session_test_jobs>")
if(APPLE)
  target_link_libraries(pld-session-testd PRIVATE "-framework Metal")
endif()
set_target_properties(pld-session-testd PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

pld_test(pld_daemon_publish_test SOURCES tests/publish_test.cpp DEPS pld_ir)

add_test(NAME pld_daemon_session_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/session")
set_tests_properties(pld_daemon_session_python PROPERTIES
  ENVIRONMENT "PALLADION_DAEMON=$<TARGET_FILE:pld-session-testd>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan.supp;PYTHONUNBUFFERED=1"
  TIMEOUT ${_pld_daemon_python_bound})
