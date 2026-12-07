# cpp/render/tier0/ — owner K5 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_render_tier0 SOURCES tier0.cpp)
pld_test(pld_render_tier0_test SOURCES tests/tier0_test.cpp DEPS pld_render_tier0)
