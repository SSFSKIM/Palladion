# cpp/render/opacity/ — C12 N6: how much covers where rays go through surfaces whose package's shader says it
# (docs/doperpowers/plans/2026-12-11-p1-c12-n6-package-shaders.md).
pld_library(pld_render_opacity SOURCES src/opacity.cpp src/rounds.cpp src/kept.cpp PUBLIC_DEPS pld_graph pld_scene pld_render_package pld_render_rays
  DEPS pld_view3d pld_rows pld_shapes pld_exprnodes_layout pld_render_context pld_opacity_shaders)
