# shaders/opacity/ — C12 N6: what goes round the kernels that ask the authors' shaders how much covers where a ray goes through
# (cpp/render/opacity).
pld_gpu_shader_library(pld_opacity_shaders NAMESPACE palladion::render::opacity::shaders NO_CONTRACT SOURCES groups.slang heads.slang kept.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_opacity_check_shaders NAMESPACE palladion::render::opacity::check NO_CONTRACT SOURCES check.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
