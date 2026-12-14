# shaders/tier0/ — owner K5 (C1 FD2): Tier 0's GPU resolve, compiled by K2's toolchain
# (tools/shaders) into `palladion/shaders/pld_tier0_shaders.h`. Two modules over one included resolve
# (tier0_resolve_common.slang): without and with the entity buffer, since Slang's Metal output hands
# every block of a module to every entry point.
pld_shader_library(pld_tier0_shaders NAMESPACE palladion::render::tier0::shaders
  SOURCES tier0_resolve.slang tier0_resolve_entity.slang tiles.slang tiles_entity.slang)
