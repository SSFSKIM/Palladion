# cpp/daemon/cli/ — owner K9 (C1 FD2, FD14): the native `palladion` command line, a client of
# palladiond for everything that starts from a .pldn (render, sheet, keys, daemon start, stop,
# status), with no Python. Its client keeps Y8's client rules (include/.../client.h). `preview` runs a
# scene script, in a Python that is already up (src/preview.h).
pld_library(pld_daemon_cli SOURCES src/client.cpp src/json.cpp src/args.cpp src/film.cpp src/preview.cpp src/said.cpp src/on_processor.cpp PUBLIC_DEPS pld_daemon_ipc)
target_include_directories(pld_daemon_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(palladion src/palladion.cpp src/master.cpp src/chunks.cpp src/alone.cpp)
target_compile_options(palladion PRIVATE -Wall -Wextra)
target_link_libraries(palladion PRIVATE pld_daemon_cli pld_daemon_jobs_wire pld_ir pld_curve pld_media_assembly pld_media_chunks pld_daemon_alone)
target_include_directories(palladion PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(palladion PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# palladion starts palladiond beside it.
add_dependencies(palladion palladiond)

pld_test(pld_daemon_cli_test SOURCES tests/cli_test.cpp DEPS pld_daemon_cli)
target_include_directories(pld_daemon_cli_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

# The value parsers and the JSON reader on malformed input.
pld_test(pld_daemon_cli_parse_test SOURCES tests/parse_test.cpp DEPS pld_daemon_cli)
target_include_directories(pld_daemon_cli_parse_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

# The native client against palladiond and K3's fake daemons, through a probe binary, in the
# scenarios K3's suite runs the Python client through (tests/py/test_native_client.py).
add_executable(pld-client-probe tests/client_probe.cpp)
target_compile_options(pld-client-probe PRIVATE -Wall -Wextra)
target_link_libraries(pld-client-probe PRIVATE pld_daemon_cli)
target_include_directories(pld-client-probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")  # testing.h
add_dependencies(pld-client-probe palladiond)
# Its bound: the slowest whole run seen, 73 s release and 181 s sanitize (both the hosted runner),
# about five times over in the sanitize build, which also leaves room for one test to run to its
# own bound (TEST_BOUND in K3's tests/py/daemon_test_bound.py, 300 s) while the rest finish.
# PYTHONUNBUFFERED: what pytest wrote survives a run that ctest ends.
if(PALLADION_SANITIZE)
  set(_pld_daemon_cli_python_bound 900)
else()
  set(_pld_daemon_cli_python_bound 600)
endif()
add_test(NAME pld_daemon_cli_python
  COMMAND "${PALLADION_PYTHON3}" -m pytest -q -p no:cacheprovider "${CMAKE_CURRENT_SOURCE_DIR}/tests/py")
set_tests_properties(pld_daemon_cli_python PROPERTIES
  ENVIRONMENT "PALLADION_DAEMON=$<TARGET_FILE:palladiond>;PLD_CLIENT_PROBE=$<TARGET_FILE:pld-client-probe>;PYTHONPATH=${CMAKE_SOURCE_DIR}/python;PYTHONUNBUFFERED=1"
  TIMEOUT ${_pld_daemon_cli_python_bound})
