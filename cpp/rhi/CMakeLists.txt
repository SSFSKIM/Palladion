# cpp/rhi/ — owner K2 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_rhi SOURCES rhi.cpp)
pld_test(pld_rhi_test SOURCES tests/rhi_test.cpp DEPS pld_rhi)
