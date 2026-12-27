# shaders/kept/ — owner C12 (3D picture): light from key instants (cpp/render/kept).
pld_gpu_shader_library(pld_kept_shaders NAMESPACE palladion::render::kept::shaders NO_CONTRACT SOURCES pack.slang span.slang between.slang between_glass.slang read.slang arrived_joined.slang arrived_key.slang arrived_kept.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/shaders/common" "${CMAKE_SOURCE_DIR}/shaders/tier1")
