# shaders/rays/ — owner C5 (3D light): the kernels beside the ray structures' builds (cpp/render/rays).
pld_gpu_shader_library(pld_rays_shaders NAMESPACE palladion::render::rays::shaders NO_CONTRACT SOURCES scene.slang)
pld_gpu_shader_library(pld_rays_check_shaders NAMESPACE palladion::render::rays::check NO_CONTRACT SOURCES check.slang)
