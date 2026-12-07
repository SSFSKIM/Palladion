# cpp/daemon/cli/ — owner K9 (C1 FD2, FD14): the native `palladion` command line, a client of
# palladiond for everything that starts from a .pldn (render, sheet, keys, daemon start, stop,
# status), with no Python. Its client keeps Y8's client rules (include/.../client.h).
pld_library(pld_daemon_cli SOURCES src/client.cpp src/json.cpp PUBLIC_DEPS pld_daemon_ipc)
target_include_directories(pld_daemon_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(palladion src/palladion.cpp)
target_compile_options(palladion PRIVATE -Wall -Wextra)
target_link_libraries(palladion PRIVATE pld_daemon_cli pld_daemon_jobs_wire)
target_include_directories(palladion PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(palladion PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# palladion starts palladiond beside it.
add_dependencies(palladion palladiond)

pld_test(pld_daemon_cli_test SOURCES tests/cli_test.cpp DEPS pld_daemon_cli)
target_include_directories(pld_daemon_cli_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
