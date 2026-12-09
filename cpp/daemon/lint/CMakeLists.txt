# cpp/daemon/lint/ — owner K9 (C1 FD2, FD14; C8 takes lint breadth): the swept checks over the
# evaluated scene (OFF_FRAME) and the layout dump palladion.layout/0.
pld_library(pld_daemon_lint SOURCES src/lint.cpp PUBLIC_DEPS pld_eval pld_ir)
pld_test(pld_daemon_lint_test SOURCES tests/lint_test.cpp DEPS pld_daemon_lint pld_ir_build)
target_include_directories(pld_daemon_lint_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
