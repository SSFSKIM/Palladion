# cpp/eval/ — owner K1 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_eval SOURCES eval.cpp)
pld_test(pld_eval_test SOURCES tests/eval_test.cpp DEPS pld_eval)
