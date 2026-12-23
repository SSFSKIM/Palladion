# cpp/render/sky/ — owner C5 (3D light): how much of the light from all round arrives at what a view shows.
pld_library(pld_render_sky SOURCES src/frame.cpp src/node.cpp
  PUBLIC_DEPS pld_graph pld_scene pld_view3d pld_render_rays DEPS pld_sky_shaders pld_render_context)
