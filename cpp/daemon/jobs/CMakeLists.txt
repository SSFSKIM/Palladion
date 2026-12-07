# cpp/daemon/jobs/ — owner K9 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_daemon_jobs SOURCES jobs.cpp)
pld_test(pld_daemon_jobs_test SOURCES tests/jobs_test.cpp DEPS pld_daemon_jobs)

# Narration clips through K1's build stages (no daemon): owner K9.
pld_test(pld_daemon_narration_test SOURCES tests/narration_test.cpp DEPS pld_ir_build pld_eval)
target_include_directories(pld_daemon_narration_test PRIVATE "${CMAKE_SOURCE_DIR}/cpp/eval/tests")
