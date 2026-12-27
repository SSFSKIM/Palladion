# shaders/shadows/ — owner C5 (3D light): how much of each lamp arrives (cpp/render/shadows).
pld_gpu_shader_library(pld_shadows_shaders NAMESPACE palladion::render::shadows::shaders NO_CONTRACT SOURCES shared_rays.slang shared_rays_glass.slang shared_rays_moves.slang shared_rays_glass_moves.slang from_first.slang
  placed.slang placed_glass.slang placed_moves.slang placed_glass_moves.slang crowd_places.slang changes.slang changes_glass.slang clouds.slang many_rays.slang many_rays_glass.slang many_rays_moves.slang many_rays_glass_moves.slang)
pld_gpu_shader_library(pld_shadows_check_shaders NAMESPACE palladion::render::shadows::check NO_CONTRACT SOURCES check.slang check_glass.slang check_moves.slang check_glass_moves.slang check_clouds.slang)
