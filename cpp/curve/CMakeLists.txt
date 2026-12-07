# cpp/curve/ — owner K5 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_curve SOURCES curve.cpp)
pld_test(pld_curve_test SOURCES tests/curve_test.cpp DEPS pld_curve)
