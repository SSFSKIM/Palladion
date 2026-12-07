# cpp/daemon/lint/ — owner K9 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_daemon_lint SOURCES lint.cpp)
pld_test(pld_daemon_lint_test SOURCES tests/lint_test.cpp DEPS pld_daemon_lint)
