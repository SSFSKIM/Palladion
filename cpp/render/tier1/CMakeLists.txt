# cpp/render/tier1/ — owner K6 (C1 FD2): Tier 1's shared path (FD10) and its output, contract Y10
# (palladion/render/tier1/tier1.h), with the transparency variants abuf_px_cs (every backend) and tile
# (Metal 4 tile memory, src/tile_mtl.mm). Its tests run in cpp/render/frame/, which drives it.
set(_tier1_sources src/tier1.cpp src/mesh_cache.cpp src/slug.cpp)
if(APPLE)
  list(APPEND _tier1_sources src/tile_mtl.mm)
  set_source_files_properties(src/tile_mtl.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
  list(APPEND _tier1_sources src/tile_none.cpp)
endif()
pld_library(pld_render_tier1 SOURCES ${_tier1_sources} DEPS pld_tier1_shaders PUBLIC_DEPS pld_render_expr_gpu pld_rhi_preset pld_rhi pld_ir)
