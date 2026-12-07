# cpp/render/delegate/ — owner K9 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_render_delegate SOURCES delegate.cpp)
pld_test(pld_render_delegate_test SOURCES tests/delegate_test.cpp DEPS pld_render_delegate)
