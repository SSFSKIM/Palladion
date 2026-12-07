# cpp/media/ — owner K7 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_media SOURCES media.cpp)
pld_test(pld_media_test SOURCES tests/media_test.cpp DEPS pld_media)
