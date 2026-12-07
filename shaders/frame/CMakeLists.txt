# shaders/frame/ — owner K6 (C1 FD2): the frame's composite (FD10), for frames without and with
# Tier-1 content, compiled by K2's toolchain (tools/shaders) into `palladion/shaders/pld_frame_shaders.h`.
pld_shader_library(pld_frame_shaders NAMESPACE palladion::render::frame::shaders SOURCES composite_2d.slang composite_3d.slang)
