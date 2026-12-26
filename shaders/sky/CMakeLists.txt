# shaders/sky/ — owner C5 (3D light): the light from all round (cpp/render/sky).
pld_gpu_shader_library(pld_sky_shaders NAMESPACE palladion::render::sky::shaders NO_CONTRACT SOURCES around.slang around_glass.slang around_take.slang around_keep.slang)
pld_gpu_shader_library(pld_sky_check_shaders NAMESPACE palladion::render::sky::check NO_CONTRACT SOURCES check.slang check_glass.slang read_back.slang study_light.slang study_keep.slang study_light_keep.slang)
