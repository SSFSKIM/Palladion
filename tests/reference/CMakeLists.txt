# tests/reference/ — owner K4 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_reference SOURCES reference.cpp)
pld_test(pld_reference_test SOURCES tests/reference_test.cpp DEPS pld_reference)
