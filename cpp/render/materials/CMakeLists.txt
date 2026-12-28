# cpp/render/materials/ — C12 N6, M7: the materials that a package's shaders give surfaces, worked out for all of a view at
# once (docs/doperpowers/plans/2026-12-11-p1-c12-n6-package-shaders.md).
pld_library(pld_render_materials SOURCES src/materials.cpp src/looks.cpp src/asked.cpp src/space.cpp PUBLIC_DEPS pld_view3d pld_render_package DEPS pld_rows pld_view3d_shaders pld_render_shadows pld_shapes)
target_include_directories(pld_render_materials PRIVATE "${CMAKE_SOURCE_DIR}/cpp/render/view3d/src")
