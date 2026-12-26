# shaders/gpu/ — owner N2 (C12): the GPU layer's Slang modules (palladion/gpu/*.slang: the table, the pushed block's
# conventions, the bump allocator; imported as palladion.gpu.<name>) and its battery's kernels, built through
# tools/shaders' pld_gpu_shader_library.
pld_gpu_shader_library(pld_gpu_battery_shaders NAMESPACE palladion::gpu::battery
  SOURCES battery/basics.slang battery/cost.slang battery/differential.slang battery/forms.slang battery/indexed.slang
          battery/msaa.slang battery/planes.slang battery/rays.slang battery/relaxed.slang battery/relaxed_other.slang battery/tile.slang battery/unmarked.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")  # msaa.slang's loadMS (palladion/msaa.slang)
