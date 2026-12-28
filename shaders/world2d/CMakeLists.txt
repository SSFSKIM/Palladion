# Layers in the world (C4, cpp/render/world2d). Contraction is off, so an output can be fused over these kernels.
pld_gpu_shader_library(pld_world2d_shaders NAMESPACE palladion::render::world2d::shaders NO_CONTRACT
  SOURCES world2d.slang world2d_planes.slang world2d_looks.slang planes2d.slang lens_plane.slang lens2d.slang over2d.slang)
