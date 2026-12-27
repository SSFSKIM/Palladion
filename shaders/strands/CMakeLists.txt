# strands.h.slang and body.slang are files to include, by the kernels of cpp/render/strands. Contraction off: their numbers reach pictures.
pld_gpu_shader_library(pld_strands_shaders NAMESPACE palladion::render::strands::shaders NO_CONTRACT
  SOURCES look.slang cells.slang sums.slang near.slang answers.slang
    first.slang round.slang picks.slang points.slang tiles.slang lay.slang shade.slang shares.slang open.slang around.slang
  INCLUDES "${CMAKE_SOURCE_DIR}/shaders/common")
