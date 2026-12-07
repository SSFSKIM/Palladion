# cpp/ir/ — owner K1 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_ir SOURCES ir.cpp)
pld_test(pld_ir_test SOURCES tests/ir_test.cpp DEPS pld_ir)
