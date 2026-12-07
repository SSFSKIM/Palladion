# cpp/render/frame/ — owner K6 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_render_frame SOURCES frame.cpp)
pld_test(pld_render_frame_test SOURCES tests/frame_test.cpp DEPS pld_render_frame)
