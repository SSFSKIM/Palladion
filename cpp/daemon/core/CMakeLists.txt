# cpp/daemon/core/ — owner K3 (C1 FD2, FD14, contract Y8): palladiond: the engine build
# id, the job registry K9 extends, the server loop, the `measure` and `shutdown` jobs,
# and the executable, written to build/<preset>/bin/palladiond.
find_package(blake3 CONFIG REQUIRED)
find_program(PALLADION_PYTHON3 python3 REQUIRED)

pld_library(pld_daemon_core
  SOURCES src/build_id.cpp src/jobs.cpp src/measure.cpp src/builtin_jobs.cpp src/job_queue.cpp
          src/server.cpp
  DEPS BLAKE3::blake3 pld_typeset
  PUBLIC_DEPS pld_daemon_ipc)

add_executable(palladiond src/palladiond.cpp)
target_compile_options(palladiond PRIVATE -Wall -Wextra)
# K9's jobs register themselves (PALLADION_DAEMON_JOBS in jobs.h): link that library
# whole so no registration is dropped for want of a reference.
target_link_libraries(palladiond PRIVATE pld_daemon_core "$<LINK_LIBRARY:WHOLE_ARCHIVE,pld_daemon_jobs>")
set_target_properties(palladiond PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# The build-id sidecar beside the binary (build_id.h), so a client need not hash 70 MB
# on every run; it is trusted only while the binary's size, mtime and inode match it.
add_custom_command(TARGET palladiond POST_BUILD
  COMMAND palladiond --write-build-id "$<TARGET_FILE:palladiond>.build-id"
  COMMENT "palladiond build-id sidecar"
  VERBATIM)

pld_test(pld_daemon_core_test SOURCES tests/core_test.cpp DEPS pld_daemon_core pld_typeset BLAKE3::blake3)

# K3.c's tests: the daemon through the Python client, as separate processes
# (tests/py/test_daemon.py). They run in this build's daemon, so the sanitize build
# runs them under AddressSanitizer and UndefinedBehaviorSanitizer.
add_test(NAME pld_daemon_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/py")
set_tests_properties(pld_daemon_python PROPERTIES
  ENVIRONMENT "PALLADION_DAEMON=$<TARGET_FILE:palladiond>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python"
  TIMEOUT 600)
