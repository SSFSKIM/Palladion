# cpp/render/expr/ — owner K8 (C1 FD2). A stub from K0: replace it freely; keep the
# directory building with `pld_library` / `pld_test` (cmake/Palladion.cmake).
pld_library(pld_render_expr SOURCES expr.cpp)
pld_test(pld_render_expr_test SOURCES tests/expr_test.cpp DEPS pld_render_expr)
