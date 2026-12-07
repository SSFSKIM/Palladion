# shaders/tier1/ — owner K6 (C1 FD2): Tier 1's shared path (FD10), one module per pass, compiled by
# K2's toolchain (tools/shaders) into `palladion/shaders/pld_tier1_shaders.h`. The other .slang files
# are included, not modules.
pld_shader_library(pld_tier1_shaders NAMESPACE palladion::render::tier1::shaders
  SOURCES tier1_opaque.slang tier1_build.slang tier1_resolve.slang)
