# cpp/daemon/core/ — owner K3 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_daemon_core SOURCES core.cpp)
pld_test(pld_daemon_core_test SOURCES tests/core_test.cpp DEPS pld_daemon_core)
