# cpp/render/tier1/ — owner K6 (C1 FD2): Tier 1's shared path (FD10) and its output, contract Y10
# (palladion/render/tier1/tier1.h). Its tests run in cpp/render/frame/, which drives it.
pld_library(pld_render_tier1 SOURCES src/tier1.cpp src/mesh_cache.cpp DEPS pld_tier1_shaders PUBLIC_DEPS pld_rhi_preset pld_rhi pld_ir)
