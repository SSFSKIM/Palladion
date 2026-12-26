# shaders/glow/ — owner C5 (3D light): what gives off light, cut, summed up in cells, and what they send (cpp/render/glow).
pld_gpu_shader_library(pld_glow_shaders NAMESPACE palladion::render::glow::shaders NO_CONTRACT SOURCES pieces.slang sums.slang maps.slang light.slang)
