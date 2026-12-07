# shaders/tier1/ — owner K6 (C1 FD2): Tier 1's shared path (FD10), compiled by K2's toolchain
# (tools/shaders) into `palladion/shaders/pld_tier1_shaders.h`. half16.slang is included, not a module.
pld_shader_library(pld_tier1_shaders NAMESPACE palladion::render::tier1::shaders SOURCES tier1.slang)
