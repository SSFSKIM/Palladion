# cpp/render/tier1/ — owner K6 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_render_tier1 SOURCES tier1.cpp)
pld_test(pld_render_tier1_test SOURCES tests/tier1_test.cpp DEPS pld_render_tier1)
