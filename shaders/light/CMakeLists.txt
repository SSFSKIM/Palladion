# lamps.slang is a file to include: its users compile it into kernels of their own. Built here are the checks alone,
# with contraction as a 3D kernel has it and without.
pld_gpu_shader_library(pld_light_check_shaders NAMESPACE palladion::render::light::check SOURCES lamps_check.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_light_check_exact_shaders NAMESPACE palladion::render::light::check_exact NO_CONTRACT
  SOURCES lamps_check.slang INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_light_layers_check_shaders NAMESPACE palladion::render::light::layers_check SOURCES layers_check.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
pld_gpu_shader_library(pld_light_strand_check_shaders NAMESPACE palladion::render::light::strand_check SOURCES strand_check.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
