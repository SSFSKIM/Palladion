# shaders/inside/: light that wanders in a body (cpp/render/inside).
pld_gpu_shader_library(pld_inside_shaders NAMESPACE palladion::render::inside::shaders NO_CONTRACT SOURCES shares.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/common")
