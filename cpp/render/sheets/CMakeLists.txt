# cpp/render/sheets/ — owner C12: the light that keeps its way through thin sheets, by rays through them.
pld_library(pld_render_sheets SOURCES src/sheets.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_ir pld_render_rays DEPS pld_view3d pld_render_met pld_sheets_shaders pld_light pld_render_context pld_exprnodes pld_rows)
