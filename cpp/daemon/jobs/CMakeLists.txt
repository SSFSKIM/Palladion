# cpp/daemon/jobs/ — owner K9 (C1 FD2, FD3, FD14): the build job's stages (pld_daemon_build:
# K1's stages with the typeset stage between them, no daemon needed) and palladiond's jobs
# (pld_daemon_jobs, registered through PALLADION_DAEMON_JOBS and linked whole into palladiond by
# cpp/daemon/core).
pld_library(pld_daemon_build SOURCES src/build.cpp DEPS pld_typeset PUBLIC_DEPS pld_ir_build pld_ir)

pld_test(pld_daemon_build_test SOURCES tests/build_test.cpp DEPS pld_daemon_build pld_eval)
target_include_directories(pld_daemon_build_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")

pld_library(pld_daemon_jobs SOURCES src/jobs.cpp PUBLIC_DEPS pld_daemon_build pld_daemon_core)
