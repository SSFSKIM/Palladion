# shaders/tier1/ — owner K6 (C1 FD2): Tier 1's shared path (FD10), one module per pass, compiled by
# K2's toolchain (tools/shaders) into `palladion/shaders/pld_tier1_shaders.h`. The other .slang files
# are included, not modules. tier1_tile is the Metal tile variant's shared functions, whose Metal
# output cpp/render/tier1/src/tile_mtl.mm completes with its hand-written entry points.
pld_shader_library(pld_tier1_shaders NAMESPACE palladion::render::tier1::shaders
  SOURCES original.slang tier1_opaque.slang tier1_build.slang tier1_card_build.slang tier1_resolve.slang tier1_direct.slang census.slang census_direct.slang split.slang split_direct.slang tier1_tile.slang
          tier1_tile_depth.slang tier1_half_check.slang tier1_half_encode_check.slang
          tier1_card_depth_check.slang tier1_card_map_check.slang)
