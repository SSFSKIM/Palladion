# cpp/render/clear/ — owner C12: what is seen in clear solids, by rays through them.
pld_library(pld_render_clear SOURCES src/clear.cpp src/thrown.cpp src/hidden.cpp src/frame.cpp src/solids.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_ir pld_render_rays DEPS pld_view3d pld_render_met pld_clear_shaders pld_light pld_render_context pld_exprnodes pld_rows)
