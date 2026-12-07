# cpp/daemon/ipc/ — owner K3 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_daemon_ipc SOURCES ipc.cpp)
pld_test(pld_daemon_ipc_test SOURCES tests/ipc_test.cpp DEPS pld_daemon_ipc)
